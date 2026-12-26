package lowering

import (
	"math/big"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

// Private COM frames inherit a runtime caller context even in a fixed project.
func (b *procedureBuilder) canFoldLocale() bool {
	return b.program.Locale.Kind == ir.LocaleFixed && b.procedure.Sender.IsZero() && b.procedure.COMPublic == nil && b.procedure.COMReceiver == nil
}

func (b *procedureBuilder) foldDateCall(n, arg *ast.Node, id stdlib.MemberID) (ir.ValueID, bool) {
	if !b.canFoldLocale() {
		return 0, false
	}
	units, _, ok := b.constantString(arg, 0)
	if !ok {
		return 0, false
	}
	text := string(utf16.Decode(units))
	date, error := b.localeTable().ParseDate(text)
	if id == stdlib.IsDate || id == stdlib.IsNumeric {
		if id == stdlib.IsNumeric {
			_, error = b.localeTable().ParseDouble(text)
		}
		if error == vbalocale.DateNeedsYear {
			return 0, false
		}
		flag := int64(0)
		if error == 0 {
			flag = -1
		}
		return b.literal(n, ir.Type{Scalar: ir.Boolean}, flag), true
	}
	if id == stdlib.CVDate {
		date, error = b.localeTable().ConvertDate(text)
	} else {
		date, error = b.localeTable().ParseDatePart(text, id == stdlib.TimeValue)
	}
	if error == vbalocale.DateNeedsYear {
		return 0, false
	}
	if error != 0 {
		return b.localeError(n, error, ir.Type{Scalar: ir.Date}), true
	}
	value := b.emit(ir.Instruction{Op: ir.OpConstant, Type: ir.Type{Scalar: ir.Date}, Float: date, Source: source(n)})
	if id == stdlib.CVDate {
		value = b.coerce(n, value, ir.Type{Scalar: ir.Variant})
	}
	return value, true
}

type localeConstant struct {
	kind    ir.Scalar
	integer int64
	number  float64
	text    string
	decimal *vbalocale.DecimalValue
}

// Only values defined in this region are considered; loads and calls never
// become constants. Following a literal's owned String boundary is safe only
// when literalConversionInput can remove that boundary before publishing.
func (b *procedureBuilder) localeConstant(value ir.ValueID, depth int) (localeConstant, bool) {
	if depth > 64 {
		return localeConstant{}, false
	}
	for _, in := range b.statement.Instructions {
		if in.ID != value {
			continue
		}
		v := localeConstant{kind: in.Type.Scalar, integer: in.Integer, number: in.Float}
		switch in.Op {
		case ir.OpConstant:
			return v, true
		case ir.OpStringLiteral, ir.OpNullString:
			v.kind = ir.String
			v.text = string(utf16.Decode(in.Units))
			return v, true
		case ir.OpDecimalConstant:
			n := new(big.Int).SetUint64(uint64(in.Decimal[2]))
			n.Lsh(n, 64)
			n.Or(n, new(big.Int).SetUint64(uint64(in.Decimal[0])|uint64(in.Decimal[1])<<32))
			if in.Decimal[3]&0x8000 != 0 {
				n.Neg(n)
			}
			v.decimal = &vbalocale.DecimalValue{Coefficient: n, Scale: int(in.Decimal[3] & 255)}
			return v, true
		case ir.OpTry:
			if len(in.Args) == 1 {
				return b.localeConstant(in.Args[0], depth+1)
			}
		case ir.OpBox, ir.OpConvert:
			if len(in.Args) != 1 {
				break
			}
			arg, ok := b.localeConstant(in.Args[0], depth+1)
			if !ok {
				break
			}
			if in.Op == ir.OpBox || in.Type.Scalar == ir.Variant {
				return arg, true
			}
			if in.Type.Scalar == ir.String || in.Type.Scalar == ir.StringView {
				if arg.kind == ir.String {
					return arg, true
				}
				break
			}
			// Infallible widening of constants often precedes an explicit CStr call.
			// Round once, as sitofp does: a 64-bit integer through Double to
			// Single can round twice and differ from the runtime conversion.
			if (in.Type.Scalar == ir.Double || in.Type.Scalar == ir.Single) && ir.IntegralStorage(ir.Type{Scalar: arg.kind}) && arg.kind != ir.Currency {
				arg.kind = in.Type.Scalar
				if arg.kind == ir.Single {
					arg.number = float64(float32(arg.integer))
				} else {
					arg.number = float64(arg.integer)
				}
				return arg, true
			}
		}
		break
	}
	return localeConstant{}, false
}

func (b *procedureBuilder) localeError(n *ast.Node, error vbalocale.Error, to ir.Type) ir.ValueID {
	result := b.emit(ir.Instruction{Op: ir.OpErrorResult, Type: ir.ResultOf(ir.Type{Scalar: ir.Void}), Effects: ir.MayRaise, Integer: int64(error), Source: source(n)})
	b.emit(ir.Instruction{Op: ir.OpTry, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{result}, OnError: ir.Propagate, Source: source(n)})
	// A typed value keeps the success continuation well formed. A constant error
	// cannot reach it; On Error uses the ordinary statement/error continuation.
	if to.Scalar == ir.String {
		return b.stringLiteral(n, nil, false)
	}
	if to.Scalar == ir.Variant {
		return b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: to, Source: source(n)})
	}
	return b.emit(ir.Instruction{Op: ir.OpConstant, Type: to, Source: source(n)})
}

func (b *procedureBuilder) foldLocaleConversion(n *ast.Node, value ir.ValueID, to ir.Type) (ir.ValueID, bool) {
	if !b.canFoldLocale() || to.Form != ir.Value {
		return 0, false
	}
	v, ok := b.localeConstant(value, 0)
	if !ok {
		return 0, false
	}
	var integer int64
	var number float64
	var error vbalocale.Error
	if v.kind == ir.String && to.Scalar != ir.String {
		switch to.Scalar {
		case ir.Boolean:
			var flag int16
			flag, error = b.localeTable().ParseBoolean(v.text)
			integer = int64(flag)
		case ir.Byte:
			integer, error = b.localeTable().ParseInteger(v.text, 8, true)
		case ir.Integer:
			integer, error = b.localeTable().ParseInteger(v.text, 16, false)
		case ir.Long:
			integer, error = b.localeTable().ParseInteger(v.text, 32, false)
		case ir.LongLong:
			integer, error = b.localeTable().ParseInteger(v.text, 64, false)
		case ir.LongPtr:
			bits := 64
			if b.program.PointerBits == 32 {
				bits = 32
			}
			integer, error = b.localeTable().ParseInteger(v.text, bits, false)
		case ir.Currency:
			integer, error = b.localeTable().ParseCurrency(v.text)
		case ir.Double:
			number, error = b.localeTable().ParseDouble(v.text)
		case ir.Single:
			var single float32
			single, error = b.localeTable().ParseSingle(v.text)
			number = float64(single)
		case ir.Date:
			number, error = b.localeTable().ConvertDate(v.text)
		default:
			return 0, false
		}
		if error == vbalocale.DateNeedsYear {
			return 0, false
		}
		// Remove only a provisional, unshared literal String; no sibling evaluation
		// or computed String owner is discarded by this optimization.
		if b.types[value].Scalar == ir.String {
			if b.literalConversionInput(value) == value {
				return 0, false
			}
		}
		if error != 0 {
			return b.localeError(n, error, to), true
		}
		return b.emit(ir.Instruction{Op: ir.OpConstant, Type: to, Integer: integer, Float: number, Source: source(n)}), true
	}
	if to.Scalar != ir.String || v.kind == ir.String {
		return 0, false
	}
	var text string
	switch v.kind {
	case ir.Boolean:
		text = b.localeTable().FormatBoolean(int16(v.integer))
	case ir.Byte, ir.Integer, ir.Long, ir.LongLong, ir.LongPtr:
		text = vbalocale.FormatInteger(v.integer)
	case ir.Single, ir.Double:
		text, error = b.localeTable().FormatFloat(v.number, v.kind == ir.Single)
	case ir.Date:
		text, error = b.localeTable().FormatDate(v.number)
	case ir.Currency:
		text = b.localeTable().FormatFixed(vbalocale.DecimalValue{Coefficient: big.NewInt(v.integer), Scale: 4})
	case ir.Variant:
		if v.decimal == nil {
			return 0, false
		}
		text = b.localeTable().FormatFixed(*v.decimal)
	default:
		return 0, false
	}
	if error != 0 {
		return b.localeError(n, error, to), true
	}
	return b.stringLiteral(n, utf16.Encode([]rune(text)), false), true
}

func (b *procedureBuilder) foldDecimalCall(n, arg *ast.Node) (ir.ValueID, bool) {
	if !b.canFoldLocale() {
		return 0, false
	}
	units, _, ok := b.constantString(arg, 0)
	if !ok {
		return 0, false
	}
	d, error := b.localeTable().ParseDecimal(string(utf16.Decode(units)))
	if error != 0 {
		return b.localeError(n, error, ir.Type{Scalar: ir.Variant}), true
	}
	magnitude := new(big.Int).Abs(d.Coefficient)
	lo := magnitude.Uint64()
	hi := new(big.Int).Rsh(magnitude, 64).Uint64()
	flags := uint32(d.Scale)
	if d.Coefficient.Sign() < 0 || d.NegativeZero {
		flags |= 0x8000
	}
	return b.emit(ir.Instruction{Op: ir.OpDecimalConstant, Type: ir.Type{Scalar: ir.Variant}, Decimal: [4]uint32{uint32(lo), uint32(lo >> 32), uint32(hi), flags}, Source: source(n)}), true
}

func (b *procedureBuilder) localeTable() vbalocale.Table {
	table, ok := vbalocale.Find(b.program.Locale.Name, b.program.Locales)
	if !ok {
		panic("unresolved folding locale")
	}
	return table
}
