package preprocessor

import (
	"fmt"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/scanner"
)

// Settings is the common CLI/editor configuration. Defines contains individual
// Name=expression assignments in order, evaluated after manifest constants.
type Settings struct {
	Locale            string   `json:"locale,omitempty"`
	DateReferenceYear int      `json:"dateReferenceYear,omitempty"`
	Profile           string   `json:"profile"`
	Defines           []string `json:"defines"`
}

// String returns the canonical, resolved profile name used in source metadata.
func (p Profile) String() string {
	resolved, err := ResolveProfile(p, strconv.IntSize)
	if err != nil {
		return "invalid"
	}
	platform := "windows"
	if resolved.Platform == Mac {
		platform = "mac"
	}
	language := "vba7"
	if resolved.Language == VBA6 {
		language = "vba6"
	}
	if resolved.Language == VB6 {
		language = "vb6"
	}
	return fmt.Sprintf("%s-%s-%d", platform, language, resolved.PointerBits)
}

// ParseProfile accepts auto, windows-vba7-{32,64}, windows-vba6-32,
// windows-vb6-32, and mac-vba{6,7}-{32,64} where the language supports the width.
func ParseProfile(name string) (Profile, error) {
	name = identifiers.Fold(name)
	if name == "" || name == "auto" {
		return Profile{}, nil
	}
	var p Profile
	parts := strings.Split(name, "-")
	if len(parts) != 3 {
		return p, fmt.Errorf("invalid conditional compilation profile %q", name)
	}
	switch parts[0] {
	case "windows":
	case "mac":
		p.Platform = Mac
	default:
		return p, fmt.Errorf("unknown compatibility platform %q", parts[0])
	}
	switch parts[1] {
	case "vba7":
	case "vba6":
		p.Language = VBA6
	case "vb6":
		p.Language = VB6
	default:
		return p, fmt.Errorf("unknown compatibility language %q", parts[1])
	}
	switch parts[2] {
	case "32":
		p.PointerBits = 32
	case "64":
		p.PointerBits = 64
	default:
		return p, fmt.Errorf("unknown compatibility width %q", parts[2])
	}
	return ResolveProfile(p, p.PointerBits)
}

// ResolveSettings validates and evaluates configuration without loading source.
// Each source rejects duplicates; explicit definitions may override manifest
// definitions. User definitions can never replace reserved built-in constants.
func ResolveSettings(settings Settings, manifest string, localeTables ...vbalocale.Table) (Options, error) {
	profile, err := ParseProfile(settings.Profile)
	if err != nil {
		return Options{}, err
	}
	options := Options{Profile: profile, Locale: settings.Locale, DateReferenceYear: settings.DateReferenceYear,
		LocaleTables: append([]vbalocale.Table(nil), localeTables...)}
	definitions, err := manifestDefinitions(manifest)
	if err != nil {
		return Options{}, err
	}
	for _, source := range [][]string{definitions, settings.Defines} {
		seen := make(map[string]bool)
		for _, definition := range source {
			if identifiers.TrimWhitespace(definition) == "" {
				return Options{}, fmt.Errorf("empty conditional compilation definition")
			}
			for _, r := range definition {
				if identifiers.IsLineBreak(r) {
					return Options{}, fmt.Errorf("conditional definition must occupy one physical line")
				}
			}
			colons, comments := definitionSeparators(definition)
			if len(colons) > 0 {
				return Options{}, fmt.Errorf("expected one Name=expression assignment per definition")
			}
			if comments {
				return Options{}, fmt.Errorf("comments are not allowed in conditional definitions")
			}
			r := Preprocess("#Const "+definition, options)
			if !r.Valid() {
				return Options{}, fmt.Errorf("conditional definition %q: %s", definition, r.Diagnostics[0].Message)
			}
			if len(r.Bindings) != 1 {
				return Options{}, fmt.Errorf("invalid conditional definition %q", definition)
			}
			for key, binding := range r.Bindings {
				if seen[key] {
					return Options{}, fmt.Errorf("duplicate conditional definition %q", binding.Name)
				}
				seen[key] = true
				if options.Constants == nil {
					options.Constants = make(map[string]Value)
				}
				options.Constants[key] = binding.Value.(Value)
			}
		}
	}
	env, err := NewEnvironment(options)
	if err != nil {
		return Options{}, err
	}
	options.Profile = env.Profile()
	options.Locale, options.DateReferenceYear = env.locale.Name, env.referenceYear
	return options, nil
}

func manifestDefinitions(text string) ([]string, error) {
	text = identifiers.TrimWhitespace(text)
	if text == "" {
		return nil, nil
	}
	if strings.HasPrefix(text, "\"") {
		s := scanner.ScannerState{Input: text}
		invalid := false
		s.SetOnError(func(ast.DiagnosticCode, int, int, string) { invalid = true })
		if s.Scan(0) != ast.KindStringLiteral {
			return nil, fmt.Errorf("invalid quoted CondComp value")
		}
		decoded := s.TokenValue
		if s.Scan(0) != ast.KindEndOfFile || invalid || len(s.Comments) != 0 {
			return nil, fmt.Errorf("invalid quoted CondComp value")
		}
		text = decoded
	}
	if identifiers.TrimWhitespace(text) == "" {
		return nil, nil
	}
	var definitions []string
	start := 0
	colons, _ := definitionSeparators(text)
	for _, pos := range colons {
		definitions = append(definitions, text[start:pos])
		start = pos + 1
	}
	definitions = append(definitions, text[start:])
	return definitions, nil
}

func definitionSeparators(text string) (colons []int, comments bool) {
	s := scanner.ScannerState{Input: text}
	var previous token
	inDate := false
	for k := s.Scan(0); k != ast.KindEndOfFile; k = s.Scan(0) {
		if k == ast.KindHASH {
			if inDate {
				inDate = false
			} else if previous.span.End() != s.TokenStart() || !(previous.kind == ast.KindNumericLiteral || previous.kind == ast.KindLineNumber || startsName(previous)) {
				// An adjacent numeric/name # is a type suffix; otherwise it
				// opens a Date literal, whose clock colons are not separators.
				inDate = true
			}
		} else if k == ast.KindCOLON && !inDate {
			colons = append(colons, s.TokenStart())
		}
		previous = token{kind: k, text: text[s.TokenStart():s.TokenEnd()], span: s.TokenRange()}
	}
	return colons, len(s.Comments) > 0
}

// CloneOptions snapshots caller-owned slices and maps.
func CloneOptions(options Options) Options {
	options.LocaleTables = append([]vbalocale.Table(nil), options.LocaleTables...)
	if options.Constants != nil {
		constants := make(map[string]Value, len(options.Constants))
		for key, value := range options.Constants {
			constants[key] = value
		}
		options.Constants = constants
	}
	return options
}

// ValidateNative checks the native profile. The compatibility platform may
// differ from the native OS; emission/linking selects the actual target ABI.
func ValidateNative(options Options) error {
	_, err := NewEnvironment(options)
	return err
}
