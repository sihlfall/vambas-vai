package preprocessor

import (
	"sort"
	"unicode/utf8"

	"golang.org/x/text/collate"
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/core"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/scanner"
)

type DiagnosticCode string

const (
	DiagnosticConfiguration     DiagnosticCode = "preprocessor-configuration"
	DiagnosticSyntax            DiagnosticCode = "preprocessor-syntax"
	DiagnosticNesting           DiagnosticCode = "preprocessor-nesting"
	DiagnosticDuplicateConstant DiagnosticCode = "preprocessor-duplicate-constant"
	DiagnosticReservedConstant  DiagnosticCode = "preprocessor-reserved-constant"
	DiagnosticUndefinedConstant DiagnosticCode = "preprocessor-undefined-constant"
	DiagnosticUnsupported       DiagnosticCode = "preprocessor-unsupported"
	DiagnosticTypeMismatch      DiagnosticCode = "preprocessor-type-mismatch"
	DiagnosticOverflow          DiagnosticCode = "preprocessor-overflow"
	DiagnosticDivisionByZero    DiagnosticCode = "preprocessor-division-by-zero"
	DiagnosticInvalidPattern    DiagnosticCode = "preprocessor-invalid-pattern"
)

// Diagnostic spans refer to the original input in UTF-8 bytes. Any diagnostic
// makes a Result invalid for code generation; MaskedText is editor recovery only.
type Diagnostic struct {
	Range   core.TextRange
	Code    DiagnosticCode
	Message string
}

type DirectiveKind = ast.ConditionalDirectiveKind

const (
	ConstDirective   = ast.ConditionalConstDirective
	IfDirective      = ast.ConditionalIfDirective
	ElseIfDirective  = ast.ConditionalElseIfDirective
	ElseDirective    = ast.ConditionalElseDirective
	EndIfDirective   = ast.ConditionalEndIfDirective
	UnknownDirective = ast.ConditionalUnknownDirective
)

type Directive = ast.ConditionalDirective
type Binding = ast.ConditionalBinding

type Result struct {
	Locale            string
	DateReferenceYear int
	Environment       map[string]Binding
	MaskedText        string
	Profile           Profile
	Directives        []Directive
	ExcludedRanges    []core.TextRange   // Ordinary excluded code; directives have their own ranges.
	Bindings          map[string]Binding // Valid module #Const values, keyed by normalized name.
	Diagnostics       []Diagnostic
}

func (r Result) Valid() bool { return len(r.Diagnostics) == 0 }

// Preprocess builds a fresh environment and processes one module. It never
// modifies caller configuration or shares module bindings between calls.
func Preprocess(source string, options Options) Result {
	env, err := NewEnvironment(options)
	if err != nil {
		return Result{MaskedText: source, Profile: options.Profile, Diagnostics: []Diagnostic{{core.NewTextRange(0, 0), DiagnosticConfiguration, err.Error()}}}
	}
	return env.Process(source)
}

type token struct {
	kind        ast.Kind
	text, value string
	span        core.TextRange
}

type conditional struct {
	index                                   int
	parentActive, active, matched, seenElse bool
}

type processor struct {
	source   string
	locale   *localeRules
	env      *Environment
	result   Result
	values   map[string]Value
	declared map[string]bool
	stack    []conditional
	overflow int // Excess nesting is counted without allocating more stack frames.
	masked   []byte
}

// Process is safe to call concurrently on an Environment. Conditions and
// #Const initializers are evaluated in source order, including excluded blocks.
func (e *Environment) Process(source string) Result {
	p := processor{env: e, result: Result{Profile: e.profile, Bindings: make(map[string]Binding)}, values: e.Constants(), declared: make(map[string]bool), masked: []byte(source)}
	p.source = source
	p.locale = &localeRules{e.locale, e.referenceYear, collate.New(e.collation, collate.IgnoreCase)}
	p.result.Locale, p.result.DateReferenceYear = e.locale.Name, e.referenceYear
	p.result.Environment = make(map[string]Binding, len(e.constants))
	for key, value := range e.constants {
		origin := "project"
		if isBuiltin(key) {
			origin = "built-in"
		}
		p.result.Environment[key] = Binding{Name: key, Range: core.UndefinedTextRange(), Value: value, Origin: origin}
	}
	s := scanner.ScannerState{Input: source, VB6CommentContinuations: e.profile.Language == VB6}
	var lexical []Diagnostic
	s.SetOnError(func(_ ast.DiagnosticCode, pos, length int, message string) {
		lexical = append(lexical, Diagnostic{core.NewTextRange(pos, pos+length), DiagnosticSyntax, message})
	})
	start := 0
	var tokens []token
	for {
		kind := s.Scan(scanner.ScanFlagNone)
		if kind != ast.KindNEWLINE && kind != ast.KindEndOfFile {
			tokens = append(tokens, token{kind, source[s.TokenStart():s.TokenEnd()], s.TokenValue, s.TokenRange()})
			continue
		}
		end := s.TokenStart()
		if len(tokens) > 1 && tokens[0].kind == ast.KindHASH && startsName(tokens[1]) && !p.startsDateLiteral(tokens) {
			p.result.Diagnostics = append(p.result.Diagnostics, lexical...)
			// Only apostrophe comments are admitted on directive lines.
			for _, comment := range s.Comments {
				if comment.Range.Pos() >= start && comment.Range.Pos() < end && source[comment.Range.Pos()] != '\'' {
					p.report(comment.Range, DiagnosticSyntax, "Only apostrophe comments are allowed after a directive")
				}
			}
			p.directive(tokens, core.NewTextRange(start, end))
			p.mask(source, start, end)
		} else if !p.active() {
			p.exclude(core.NewTextRange(start, s.TokenEnd()))
			p.mask(source, start, end)
		}
		if kind == ast.KindEndOfFile {
			break
		}
		start = s.TokenEnd()
		tokens = tokens[:0]
		lexical = lexical[:0]
		// Comments are only needed for the current logical line.
		s.Comments = s.Comments[:0]
	}
	for _, frame := range p.stack {
		p.report(p.result.Directives[frame.index].Range, DiagnosticNesting, "Missing #End If")
	}
	if p.overflow > 0 {
		p.report(core.NewTextRange(len(source), len(source)), DiagnosticNesting, "Unterminated conditional nesting beyond the limit")
	}
	sort.SliceStable(p.result.Diagnostics, func(i, j int) bool { return p.result.Diagnostics[i].Range.Pos() < p.result.Diagnostics[j].Range.Pos() })
	p.result.MaskedText = string(p.masked)
	return p.result
}

func (p *processor) active() bool {
	return p.overflow == 0 && (len(p.stack) == 0 || p.stack[len(p.stack)-1].active)
}

func (p *processor) report(span core.TextRange, code DiagnosticCode, message string) {
	p.result.Diagnostics = append(p.result.Diagnostics, Diagnostic{span, code, message})
}

func (p *processor) mask(source string, start, end int) {
	for i := start; i < end; {
		r, n := utf8.DecodeRuneInString(source[i:end])
		if !identifiers.IsLineBreak(r) {
			for j := i; j < i+n; j++ {
				p.masked[j] = ' '
			}
		}
		i += n
	}
}

func (p *processor) exclude(span core.TextRange) {
	if span.Len() == 0 {
		return
	}
	ranges := p.result.ExcludedRanges
	if len(ranges) > 0 && ranges[len(ranges)-1].End() == span.Pos() {
		p.result.ExcludedRanges[len(ranges)-1] = ranges[len(ranges)-1].WithEnd(span.End())
	} else {
		p.result.ExcludedRanges = append(ranges, span)
	}
}

func startsName(t token) bool {
	r, _ := utf8.DecodeRuneInString(t.text)
	return identifiers.IsStart(r)
}

func (p *processor) startsDateLiteral(tokens []token) bool {
	// A named-month Date literal can also begin with # and a name. Leave valid
	// ordinary literals to the parser instead of inventing an unknown directive.
	for _, t := range tokens[2:] {
		if t.kind == ast.KindHASH {
			_, err := p.locale.parseDateLiteral(p.source[tokens[0].span.End():t.span.Pos()])
			return err == nil
		}
	}
	return false
}

func (p *processor) directive(tokens []token, span core.TextRange) {
	parent := -1
	if len(p.stack) > 0 {
		parent = p.stack[len(p.stack)-1].index
	}
	d := Directive{Kind: UnknownDirective, Range: span, Parent: parent, Group: -1, NameRange: core.UndefinedTextRange(), ExpressionRange: core.UndefinedTextRange()}
	rest := tokens[2:]
	switch identifiers.Fold(tokens[1].text) {
	case "const":
		d.Kind = ConstDirective
	case "if":
		d.Kind = IfDirective
	case "elseif":
		d.Kind = ElseIfDirective
	case "else":
		d.Kind = ElseDirective
	case "endif":
		d.Kind = EndIfDirective
	case "end":
		if len(rest) > 0 && rest[0].kind == ast.KindIF {
			d.Kind, rest = EndIfDirective, rest[1:]
		}
	}
	index := len(p.result.Directives)
	if d.Kind == ConstDirective {
		p.constant(&d, rest)
	} else if d.Kind == IfDirective || d.Kind == ElseIfDirective {
		if len(rest) == 0 || rest[len(rest)-1].kind != ast.KindTHEN {
			p.report(span, DiagnosticSyntax, "Conditional directive requires an expression followed by Then")
		} else {
			rest = rest[:len(rest)-1]
			v, ok := p.expression(rest, &d)
			if ok {
				d.LocaleDependent = d.LocaleDependent || v.kind == String
				b, err := v.truth(p.locale)
				if err != nil {
					p.evalDiagnostic(d.ExpressionRange, err)
				} else {
					d.Value, d.Evaluated = BooleanValue(b), true
				}
			}
		}
	} else if d.Kind == UnknownDirective {
		p.report(tokens[1].span, DiagnosticUnsupported, "Unsupported preprocessor directive")
	} else if len(rest) != 0 {
		p.report(rest[0].span.WithEnd(rest[len(rest)-1].span.End()), DiagnosticSyntax, "Unexpected code after directive")
	}
	truth := false
	if d.Evaluated {
		n, _ := d.Value.Int64()
		truth = n != 0
	}
	switch d.Kind {
	case IfDirective:
		d.Group = index
		if p.overflow > 0 || len(p.stack) >= p.env.maxNesting {
			if p.overflow == 0 {
				p.report(span, DiagnosticNesting, "Conditional nesting limit exceeded")
			}
			p.overflow++
		} else {
			active := p.active() && truth
			p.stack = append(p.stack, conditional{index: index, parentActive: p.active(), active: active, matched: truth})
			d.Selected = active
		}
	case ElseIfDirective, ElseDirective:
		if p.overflow > 0 {
			break
		}
		if len(p.stack) == 0 {
			p.report(span, DiagnosticNesting, "Branch directive has no matching #If")
			break
		}
		f := &p.stack[len(p.stack)-1]
		d.Group, d.Parent = f.index, p.result.Directives[f.index].Parent
		if f.seenElse {
			p.report(span, DiagnosticNesting, "No branch may follow #Else")
			f.active = false
		} else {
			if d.Kind == ElseDirective {
				truth, f.seenElse = true, true
			}
			f.active = f.parentActive && !f.matched && truth
			f.matched = f.matched || truth
			d.Selected = f.active
		}
	case EndIfDirective:
		if p.overflow > 0 {
			p.overflow--
			break
		}
		if len(p.stack) == 0 {
			p.report(span, DiagnosticNesting, "#End If has no matching #If")
			break
		}
		f := p.stack[len(p.stack)-1]
		d.Group, d.Parent = f.index, p.result.Directives[f.index].Parent
		p.stack = p.stack[:len(p.stack)-1]
	}
	p.result.Directives = append(p.result.Directives, d)
}

func (p *processor) constant(d *Directive, tokens []token) {
	if len(tokens) == 0 {
		p.report(d.Range, DiagnosticSyntax, "#Const requires a name and initializer")
		return
	}
	name, span := tokens[0].text, tokens[0].span
	rest := tokens[1:]
	if len(rest) > 0 && rest[0].span.Pos() == span.End() && suffix(rest[0].kind) != "" {
		name += rest[0].text
		span = span.WithEnd(rest[0].span.End())
		rest = rest[1:]
	}
	d.Name, d.NameRange = name, span
	key, valid := nameKey(name)
	if !valid {
		p.report(span, DiagnosticSyntax, "Invalid conditional constant name")
		return
	}
	if isBuiltin(key) {
		p.report(span, DiagnosticReservedConstant, "Built-in conditional constants cannot be redefined")
		return
	}
	if p.declared[key] {
		p.report(span, DiagnosticDuplicateConstant, "Conditional constant already declared in this module")
		return
	}
	p.declared[key] = true
	// An invalid module declaration still shadows the project binding.
	delete(p.values, key)
	if len(rest) == 0 || rest[0].kind != ast.KindEQ {
		p.report(d.Range, DiagnosticSyntax, "Expected = after conditional constant name")
		return
	}
	value, ok := p.expression(rest[1:], d)
	if ok {
		value.variant = true
		d.Value, d.Evaluated = value, true
		p.values[key] = value
		p.result.Bindings[key] = Binding{Name: name, Range: span, Value: value, Origin: "module"}
	}
}

func (p *processor) expression(tokens []token, d *Directive) (Value, bool) {
	if len(tokens) == 0 {
		p.report(d.Range, DiagnosticSyntax, "Conditional expression expected")
		return Value{}, false
	}
	d.ExpressionRange = tokens[0].span.WithEnd(tokens[len(tokens)-1].span.End())
	e := expressionParser{
		tokens:          tokens,
		values:          p.values,
		rejectUndefined: d.Kind == ConstDirective && p.env.profile.Language != VB6,
		profile:         p.env.profile,
		bindings:        p.result.Bindings,
		environment:     p.result.Environment,
		source:          p.source,
		locale:          p.locale,
	}
	v, err := e.parse()
	d.References = e.references
	d.LocaleDependent = e.localeDependent
	if err != nil {
		span := e.errorRange
		if !span.IsValid() {
			span = d.ExpressionRange
		}
		p.evalDiagnostic(span, err)
		return Value{}, false
	}
	return v, true
}

func (p *processor) evalDiagnostic(span core.TextRange, err error) {
	code := DiagnosticSyntax
	if e, ok := err.(*evaluationError); ok {
		code = e.code
	}
	p.report(span, code, err.Error())
}
