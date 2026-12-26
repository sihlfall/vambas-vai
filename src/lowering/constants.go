package lowering

import (
	"math"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/internal/vbadate"
	"sihlfall.ch/vambas-vai/ir"
)

// Empty has a numeric coercion of zero, but a Variant Const must retain its
// Empty tag. Follow only Variant constant aliases, so typed numeric constants
// initialized with Empty keep their declared numeric value.
func (l *lowerer) constantEmpty(n *ast.Node, depth int) bool {
	if n == nil || depth > 256 || l.checker.GetTypeAtLocation(n).Kind != checker.TypeVariant {
		return false
	}
	switch n.Kind {
	case ast.KindEMPTY:
		return true
	case ast.KindParenthesizedExpression:
		return l.constantEmpty(n.AsParenthesizedExpression().Inner, depth+1)
	case ast.KindIdentifier, ast.KindPropertyAccessExpression:
		symbol := l.checker.GetSymbolAtLocation(n)
		if ast.IsConstantSymbol(symbol) && symbol.ValueDeclaration != nil && symbol.ValueDeclaration.Kind == ast.KindVariableDeclaration {
			return l.constantEmpty(symbol.ValueDeclaration.AsVariableDeclaration().Initializer, depth+1)
		}
	}
	return false
}

func (b *procedureBuilder) numericLiteral(n *ast.Node, t ir.Type, value float64) ir.ValueID {
	if ir.Wide(t) {
		if value == 0 {
			return b.literal(n, t, 0)
		}
		b.unsupported(n, "wide constant requires exact integer metadata")
		return 0
	}
	if t.Scalar == ir.Date {
		return b.emit(ir.Instruction{Op: ir.OpConstant, Type: t, Float: value, Source: source(n)})
	}
	if ir.Floating(t) {
		return b.emit(ir.Instruction{Op: ir.OpConstant, Type: t, Float: value, Source: source(n)})
	}
	return b.literal(n, t, int64(value))
}

// Currency literals retain their decimal spelling through exact constant
// evaluation; neither Double rounding nor runtime String allocation is involved.
func (b *procedureBuilder) currencyLiteral(site *ast.Node, spelling string) ir.ValueID {
	value, ok := checker.ParseCurrencyLiteral(spelling)
	if !ok {
		b.unsupported(site, "out-of-range Currency literal")
		return 0
	}
	return b.literal(site, ir.Type{Scalar: ir.Currency}, value)
}

func (b *procedureBuilder) validateDefault(p *checker.Parameter) {
	if p.Modifiers&ast.ParameterOptional == 0 {
		return
	}
	if p.Type.Kind == checker.TypeLongLong || p.Type.Kind == checker.TypeLongPtr {
		if p.Default != nil {
			if _, ok := b.checker.GetWideConstantExpression(p.Default); !ok {
				b.unsupported(p.Declaration, "wide optional parameter defaults")
			}
		}
		return
	}
	if p.Type.Kind == checker.TypeArray || p.Type.Kind == checker.TypeStructure {
		b.unsupported(p.Declaration, "array/UDT optional parameters")
		return
	}
	if p.Default == nil {
		return
	}
	if p.Type.Kind == checker.TypeCurrency {
		return
	}
	if objectType := p.Type.Kind == checker.TypeClass || p.Type.Kind == checker.TypeObject; objectType && p.Default.Kind == ast.KindNOTHING {
		return
	}
	if units, _, ok := b.constantString(p.Default, 0); ok {
		if p.Type.Kind == checker.TypeString || p.Type.Kind == checker.TypeVariant {
			return
		}
		text := string(utf16.Decode(units))
		if p.Type.Kind == checker.TypeBoolean && (strings.EqualFold(text, "True") || strings.EqualFold(text, "False")) {
			return
		}
	}
	if value, ok := b.checker.GetNumericConstantExpression(p.Default); ok {
		switch p.Type.Kind {
		case checker.TypeByte:
			value = math.RoundToEven(value)
			if value < 0 || value > 255 {
				b.unsupported(p.Default, "out-of-range optional default")
			}
		case checker.TypeInteger:
			value = math.RoundToEven(value)
			if value < math.MinInt16 || value > math.MaxInt16 {
				b.unsupported(p.Default, "out-of-range optional default")
			}
		case checker.TypeLong:
			value = math.RoundToEven(value)
			if value < math.MinInt32 || value > math.MaxInt32 {
				b.unsupported(p.Default, "out-of-range optional default")
			}
		case checker.TypeSingle:
			if math.IsInf(float64(float32(value)), 0) {
				b.unsupported(p.Default, "out-of-range optional default")
			}
		case checker.TypeDate:
			if !vbadate.Valid(value) {
				b.unsupported(p.Default, "out-of-range Date optional default")
			}
		}
		return
	}
	if p.Type.Kind == checker.TypeVariant && (p.Default.Kind == ast.KindNULL || p.Default.Kind == ast.KindEMPTY) {
		return
	}
	b.unsupported(p.Default, "nonconstant or unsupported optional defaults")
}

// Evaluate explicit Declare defaults once, even if the import is never called.
// The resulting metadata supplies the same typed value to every omitted call.
func (l *lowerer) declareDefault(n *ast.Node, externalType ir.ExternalType) *ir.ExternalConstant {
	t, _ := ir.ExternalNativeType(externalType)
	c := &ir.ExternalConstant{Type: externalType, Source: source(n)}
	switch t.Scalar {
	case ir.Record:
		l.unsupported(n, "explicit Optional record defaults")
		return nil
	case ir.String:
		if units, null, ok := l.constantString(n, 0); ok {
			c.Units, c.NullString = units, null
			return c
		}
		l.unsupported(n, "Declare Optional String defaults other than String constants")
		return nil
	case ir.LongLong, ir.LongPtr:
		value, ok := l.checker.GetWideConstantExpression(n)
		if ok && (t.Scalar != ir.LongPtr || l.program.PointerBits != 32 || value >= math.MinInt32 && value <= math.MaxInt32) {
			c.Integer = value
			return c
		}
		l.unsupported(n, "out-of-range or nonconstant Declare Optional wide default")
		return nil
	case ir.Currency:
		if value, ok := l.checker.GetCurrencyDefault(n); ok {
			c.Integer = value
			return c
		}
		l.unsupported(n, "out-of-range or nonconstant Currency optional default")
		return nil
	}
	if t.Scalar == ir.Boolean {
		if units, _, ok := l.constantString(n, 0); ok {
			text := string(utf16.Decode(units))
			if strings.EqualFold(text, "true") {
				c.Integer = -1
				return c
			}
			if strings.EqualFold(text, "false") {
				return c
			}
		}
	}
	value, ok := l.checker.GetNumericConstantExpression(n)
	if !ok {
		l.unsupported(n, "nonconstant Declare Optional numeric defaults")
		return nil
	}
	switch t.Scalar {
	case ir.Boolean:
		if value != 0 {
			c.Integer = -1
		}
		return c
	case ir.Byte, ir.Integer, ir.Long:
		value = math.RoundToEven(value)
		if value >= math.MinInt32 && value <= math.MaxInt32 &&
			(t.Scalar != ir.Byte || value >= 0 && value <= math.MaxUint8) &&
			(t.Scalar != ir.Integer || value >= math.MinInt16 && value <= math.MaxInt16) {
			c.Integer = int64(value)
			return c
		}
	case ir.Single:
		c.Float = float64(float32(value))
		if !math.IsInf(c.Float, 0) {
			return c
		}
	case ir.Double:
		c.Float = value
		return c
	case ir.Date:
		if vbadate.Valid(value) {
			c.Float = value
			return c
		}
	}
	l.unsupported(n, "out-of-range Declare Optional default")
	return nil
}

func (b *procedureBuilder) declareDefaultArgument(site *ast.Node, p *checker.Parameter, formal ir.ExternalParameter) ir.ValueID {
	t, _ := ir.ExternalNativeType(formal.Type)
	c := formal.Default
	if t.Scalar == ir.String {
		if c == nil {
			return b.stringLiteral(site, nil, true)
		}
		return b.stringLiteral(site, c.Units, c.NullString)
	}
	if c == nil {
		return b.defaultArgument(site, p)
	}
	if ir.Floating(t) || t.Scalar == ir.Date {
		return b.numericLiteral(site, t, c.Float)
	}
	return b.literal(site, t, c.Integer)
}

// Materialize constants at the caller's source location. An omitted ByRef
// parameter receives a fresh activation-local temporary, never library storage.
func (b *procedureBuilder) defaultArgument(site *ast.Node, p *checker.Parameter) ir.ValueID {
	t := b.scalar(site, p.Type, false)
	n := p.Default
	if t.Scalar == ir.Record {
		if n != nil {
			b.unsupported(site, "explicit UDT optional default value")
			return 0
		}
		slot := b.addSlot(site, nil, "$default.record", t, ir.Temporary, false)
		ref := t
		ref.Form = ir.Reference
		address := b.emit(ir.Instruction{Op: ir.OpAddress, Type: ref, Slot: slot, Source: source(site)})
		return b.operation(site, ir.OpReadReference, t, ir.MayRaise|ir.ManagesLifetime, address)
	}
	if ir.Wide(t) {
		if n == nil {
			return b.literal(site, t, 0)
		}
		if value, ok := b.checker.GetWideConstantExpression(n); ok {
			return b.literal(site, t, value)
		}
		b.unsupported(site, "wide optional default value")
		return 0
	}
	if n == nil {
		if ir.IsObject(t) {
			return b.emit(ir.Instruction{Op: ir.OpObjectNull, Type: t, Source: source(site)})
		}
		if t.Scalar == ir.String {
			return b.stringLiteral(site, nil, false)
		}
		return b.numericLiteral(site, t, 0)
	}
	if n.Kind == ast.KindNOTHING && ir.IsObject(t) {
		return b.emit(ir.Instruction{Op: ir.OpObjectNull, Type: t, Source: source(site)})
	}
	if t.Scalar == ir.Currency {
		if value, ok := b.checker.GetCurrencyDefault(n); ok {
			return b.literal(site, t, value)
		}
		b.unsupported(n, "out-of-range or nonconstant Currency optional default")
		return 0
	}
	if value, ok := b.checker.GetCurrencyConstantExpression(n); ok {
		v := b.literal(site, ir.Type{Scalar: ir.Currency}, value)
		if t.Scalar == ir.String {
			v = b.coerce(site, v, ir.Type{Scalar: ir.Variant})
		}
		return b.coerce(site, v, t)
	}
	if t.Scalar == ir.Variant && b.constantEmpty(n, 0) {
		return b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: t, Source: source(site)})
	}
	if units, null, ok := b.constantString(n, 0); ok {
		if t.Scalar == ir.Boolean {
			text := string(utf16.Decode(units))
			if strings.EqualFold(text, "True") {
				return b.literal(site, t, -1)
			}
			if strings.EqualFold(text, "False") {
				return b.literal(site, t, 0)
			}
		}
		v := b.stringLiteral(site, units, null)
		if t.Scalar != ir.String && t.Scalar != ir.Variant {
			v = b.coerce(site, v, ir.Type{Scalar: ir.Variant})
		}
		return b.coerce(site, v, t)
	}
	if n.Kind == ast.KindNULL || n.Kind == ast.KindEMPTY {
		code := int64(0)
		if n.Kind == ast.KindNULL {
			code = 1
		}
		return b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: t, Integer: code, Source: source(site)})
	}
	value, ok := b.checker.GetNumericConstantExpression(n)
	if !ok {
		b.unsupported(site, "optional default value")
		return 0
	}
	// Coerce the constant's own declared value first, then the parameter type.
	from := b.scalar(site, b.checker.GetTypeAtLocation(n), false)
	if actual := b.checker.GetNumericConstantType(b.checker.GetSymbolAtLocation(ast.SkipParentheses(n))); from.Scalar == ir.Variant && actual != nil && actual.Kind == checker.TypeDate {
		from = ir.Type{Scalar: ir.Date}
	}
	if from.Scalar == ir.Boolean {
		if value != 0 {
			value = -1
		}
	}
	if from.Scalar == ir.Integer || from.Scalar == ir.Long {
		value = math.RoundToEven(value)
	}
	v := b.numericLiteral(site, from, value)
	if t.Scalar == ir.String {
		v = b.coerce(site, v, ir.Type{Scalar: ir.Variant})
	}
	return b.coerce(site, v, t)
}

func (b *procedureBuilder) argumentTemporary(site *ast.Node, value ir.ValueID, name string) ir.ValueID {
	return b.temporaryStorage(site, value, name, b.store)
}

// copiedArgumentTemporary keeps value usable after initializing the temporary.
func (b *procedureBuilder) copiedArgumentTemporary(site *ast.Node, value ir.ValueID, name string) ir.ValueID {
	return b.temporaryStorage(site, value, name, b.storeCopy)
}

func (b *procedureBuilder) temporaryStorage(site *ast.Node, value ir.ValueID, name string, store func(*ast.Node, ir.SlotID, ir.ValueID)) ir.ValueID {
	t := b.types[value]
	if t.Scalar == ir.String {
		// A copied scalar String gets dynamic storage even when its source was fixed.
		t = ir.StringValueType(t)
	}
	if t.Scalar == ir.ObjectInstanceOf {
		t = ir.ViewOf(t.Class)
	}
	return b.argumentStorage(site, value, name, t, store)
}

func (b *procedureBuilder) typedArgumentTemporary(site *ast.Node, value ir.ValueID, name string, t ir.Type) ir.ValueID {
	if !ir.IsObject(t) {
		return b.argumentTemporary(site, value, name)
	}
	return b.argumentStorage(site, value, name, t, b.store)
}

func (b *procedureBuilder) argumentStorage(site *ast.Node, value ir.ValueID, name string, t ir.Type, store func(*ast.Node, ir.SlotID, ir.ValueID)) ir.ValueID {
	slot := b.addSlot(site, nil, name, t, ir.Temporary, false)
	store(site, slot, value)
	t.Form = ir.Reference
	return b.emit(ir.Instruction{Op: ir.OpAddress, Type: t, Slot: slot, Source: source(site)})
}
