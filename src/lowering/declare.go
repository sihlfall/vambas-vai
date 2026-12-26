package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/compat"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
	"strconv"
	"strings"
)

type nativeImport struct {
	intrinsic compat.Intrinsic
	external  ir.ExternalProcedure
}

func (l *lowerer) declareExternal(file *ast.SourceFile, n *ast.Node) {
	d := n.AsDeclareDeclaration()
	sig := l.checker.GetSignatureFromDeclaration(n)
	if d.PtrSafe == nil && l.program.PointerBits != 32 {
		l.unsupported(n, "Declare declarations without PtrSafe in the Windows x64 profile")
		return
	}
	x := ir.ExternalProcedure{Name: file.ModuleName + "." + d.Name.AsIdentifier().Text, Class: l.classes[file.Symbol], Public: d.Modifiers&ast.ModifierPrivate == 0, PtrSafe: d.PtrSafe != nil, IsSub: d.Keyword.Kind == ast.KindSUB, Library: d.Library.AsStringLiteral().Text, Source: source(n)}
	if d.Alias != nil {
		x.Alias = d.Alias.AsStringLiteral().Text
	}
	if x.Class != 0 {
		x.Public = false
	}
	convert := func(site *ast.Node, t *checker.Type, result, byVal bool) ir.ExternalType {
		switch t.Kind {
		case checker.TypeLongPtr:
			return ir.ExternalType{Kind: ir.ExternalLongPtr}
		case checker.TypeLongLong:
			return ir.ExternalType{Kind: ir.ExternalLongLong}
		}
		switch t.Kind {
		case checker.TypeBoolean, checker.TypeByte, checker.TypeInteger, checker.TypeLong, checker.TypeSingle, checker.TypeDouble, checker.TypeCurrency, checker.TypeDate:
			return ir.ExternalType{Type: l.scalar(site, t, false)}
		case checker.TypeString:
			return ir.ExternalType{Type: ir.Type{Scalar: ir.String}}
		case checker.TypeVariant:
			return ir.ExternalType{Type: ir.Type{Scalar: ir.Variant}}
		case checker.TypeObject:
			return ir.ExternalType{Type: ir.Type{Scalar: ir.Object}}
		case checker.TypeClass:
			if t.Symbol != nil && t.Symbol.Library == stdlib.IUnknown {
				return ir.ExternalType{Kind: ir.ExternalInterface, Type: ir.Type{Scalar: ir.Object}}
			}
			if class := l.classes[t.Symbol]; class != 0 && (byVal || l.program.Classes[class-1].COM != nil) {
				return ir.ExternalType{Kind: ir.ExternalInterface, Type: ir.DeclaredAs(class)}
			}
		case checker.TypeStructure:
			return ir.ExternalType{Type: l.scalar(site, t, false)}
		case checker.TypeVoid:
			if result {
				return ir.ExternalType{Type: ir.Type{Scalar: ir.Void}}
			}
		}
		l.unsupported(site, "Declare marshalling for "+t.String())
		return ir.ExternalType{}
	}
	x.ReturnType = convert(n, sig.ReturnType, true, false)
	if _, ok := ir.ExternalResultType(x.ReturnType, l.program.Records); !ok {
		l.unsupported(n, "Declare result requires a supported Windows x64 representation")
	}
	for _, p := range sig.Parameters {
		optional := p.Modifiers&ast.ParameterOptional != 0
		if p.Modifiers&ast.ParameterParamArray != 0 {
			l.unsupported(p.Declaration, "Declare ParamArray parameters")
			continue
		}
		if p.IsAny() {
			if optional {
				l.unsupported(p.Declaration, "Declare Optional As Any parameters")
				continue
			}
			x.Parameters = append(x.Parameters, ir.ExternalParameter{Name: p.Name, Type: ir.ExternalType{Kind: ir.ExternalAny}, Array: p.IsAnyArray(), ByRef: p.IsByRef(), Source: source(p.Declaration)})
			continue
		}
		t := p.Type
		array := t.Kind == checker.TypeArray
		if array {
			t = t.ElementType
			switch t.Kind {
			case checker.TypeBoolean, checker.TypeByte, checker.TypeInteger, checker.TypeLong, checker.TypeSingle, checker.TypeDouble, checker.TypeCurrency, checker.TypeDate, checker.TypeString, checker.TypeVariant, checker.TypeObject, checker.TypeStructure:
			default:
				l.unsupported(p.Declaration, "Declare array parameters require ByRef SAFEARRAYs of scalars, Strings, scalar-only Variants, Objects or supported records")
				continue
			}
		}
		parameter := ir.ExternalParameter{Name: p.Name, Type: convert(p.Declaration, t, false, !p.IsByRef()), Array: array, ByRef: p.IsByRef(), Optional: optional, Source: source(p.Declaration)}
		if _, ok := ir.ExternalParameterNativeType(parameter, l.program.Records); !ok {
			switch {
			case optional && array:
				l.unsupported(p.Declaration, "Declare Optional array parameters")
			case array:
				l.unsupported(p.Declaration, "Declare array parameters require ByRef SAFEARRAYs of scalars, Strings, scalar-only Variants, Objects or supported records")
			case parameter.Type.Type.Scalar == ir.Record:
				l.unsupported(p.Declaration, "Declare UDT parameters require supported Windows x64 record representations")
			case optional:
				l.unsupported(p.Declaration, "Declare Optional "+p.Type.String()+" parameters")
			}
		} else if optional && p.Default != nil {
			parameter.Default = l.declareDefault(p.Default, parameter.Type)
		}
		x.Parameters = append(x.Parameters, parameter)
	}
	if x.Library == "" || strings.ContainsRune(x.Library, 0) || strings.ContainsRune(x.Alias, 0) {
		l.unsupported(n, "invalid Declare library or entry point")
	}
	entry := x.Alias
	if entry == "" {
		entry = d.Name.AsIdentifier().Text
	}
	if strings.HasPrefix(entry, "#") {
		ordinal, err := strconv.ParseUint(entry[1:], 10, 16)
		if err != nil || ordinal == 0 {
			l.unsupported(n, "Declare ordinal must be in 1..65535")
		}
	}
	for _, c := range entry {
		if c > 127 {
			l.unsupported(n, "non-ASCII Declare export names")
		}
	}
	if intrinsic, err := l.compatibility.ResolveForTarget(x, l.program.PointerBits, l.program.Records...); err != nil {
		l.unsupported(n, err.Error())
		return
	} else if intrinsic != compat.None {
		l.nativeImports[n] = nativeImport{intrinsic: intrinsic, external: x}
		return
	}
	l.addExternal(n, x)
}

func (l *lowerer) addExternal(n *ast.Node, x ir.ExternalProcedure) {
	x.ID = ir.ExternalID(len(l.program.Externals) + 1)
	l.externals[n] = x.ID
	l.program.Externals = append(l.program.Externals, x)
}

func (b *procedureBuilder) nativeImportCall(n *ast.Node, r *checker.CallResolution, intrinsic compat.Intrinsic) ir.ValueID {
	switch intrinsic {
	case compat.MoveMemory:
		return b.moveMemoryCall(n, r)
	case compat.ZeroMemory, compat.AnsiStringLength, compat.PerformanceCounter, compat.PerformanceFrequency, compat.LocalSystemTime, compat.Sleep:
		return b.hostImportCall(n, r, intrinsic)
	case compat.GetTickCount:
		ns := b.operation(n, ir.OpBootClockRead, ir.Type{Scalar: ir.LongLong}, ir.MayRaise|ir.ReadsClock)
		return b.operation(n, ir.OpTickCount32, ir.Type{Scalar: ir.Long}, 0, ns)
	case compat.RTCCallByName, compat.RTCCallByNameResult:
		args := make([]ir.ValueID, 5)
		offset := 0
		if intrinsic == compat.RTCCallByNameResult {
			offset = 1
		}
		var destination ir.ValueID
		for _, arg := range r.Arguments {
			var value ir.ValueID
			index := arg.ParameterIndex - offset
			if index == 3 || index == -1 {
				if arg.Mode == checker.ArgumentReference {
					value = b.reference(arg.Expression, arg.Storage)
				} else {
					value = b.argumentTemporary(arg.Expression, b.conversion(arg.Expression, b.expression(arg.Expression), arg.Conversion), "$rtc.argument")
				}
			} else if index == 0 {
				value = b.coerce(arg.Expression, b.objectExpression(arg.Expression), ir.Type{Scalar: ir.Object})
			} else {
				value = b.conversion(arg.Expression, b.expression(arg.Expression), arg.Conversion)
				if index == 1 {
					value = b.coerce(arg.Expression, value, ir.Type{Scalar: ir.LongPtr})
				}
			}
			if index == -1 {
				destination = value
			} else {
				args[index] = value
			}
		}
		result := b.operation(n, ir.OpRTCCallByName, ir.Type{Scalar: ir.Variant}, ir.MayRaise|ir.ManagesLifetime|ir.WritesStorage|ir.CallsExternal, args...)
		if destination != 0 {
			t := b.types[destination]
			t.Form = ir.Value
			b.writeReference(n, destination, b.coerce(n, result, t))
			return b.literal(n, ir.Type{Scalar: ir.Long}, 0)
		}
		return result
	default:
		b.unsupported(n, "unknown native import")
		return 0
	}
}

func (b *procedureBuilder) wideLiteral(n *ast.Node, spelling string, t ir.Type, negate bool) ir.ValueID {
	text := strings.TrimSuffix(strings.ToLower(spelling), "^")
	base := 10
	if strings.HasPrefix(text, "&h") {
		text = text[2:]
		base = 16
	} else if strings.HasPrefix(text, "&o") {
		text = text[2:]
		base = 8
	}
	bits, err := strconv.ParseUint(text, base, 64)
	valid := err == nil
	if base == 10 {
		limit := uint64(1)<<63 - 1
		if negate {
			limit++ // The magnitude of the decimal MinInt64 spelling is valid.
		}
		valid = valid && bits <= limit
	} else if negate && bits == uint64(1)<<63 {
		valid = false // Negating the signed radix MinInt64 would overflow.
	}
	if !valid {
		b.unsupported(n, "out-of-range wide literal")
		return 0
	}
	value := int64(bits)
	if negate {
		value = -value
	}
	return b.literal(n, t, value)
}
