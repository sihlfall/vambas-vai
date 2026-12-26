package lowering

import (
	"fmt"
	"slices"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
)

// Specialization supplies the effective type and passing mode to the existing
// argument preparation without modifying the checked snapshot.
func (b *procedureBuilder) specializeExternal(r *checker.CallResolution, x ir.ExternalProcedure) (*checker.CallResolution, []ir.ExternalArgument, bool) {
	var bindings []ir.ExternalArgument
	call := *r
	for i, arg := range r.Arguments {
		wildcard := arg.Parameter.IsAny()
		override := arg.ExternalByVal && arg.Parameter.IsByRef()
		if !wildcard && !override {
			continue
		}
		if bindings == nil {
			bindings = make([]ir.ExternalArgument, len(x.Parameters))
			call.Arguments = append([]*checker.ArgumentBinding(nil), r.Arguments...)
		}
		binding, parameter := *arg, *arg.Parameter
		native := &bindings[arg.ParameterIndex]
		native.ByVal = override
		if wildcard {
			var ok bool
			native.Type, ok = b.externalAnyType(arg)
			if !ok {
				return r, nil, false
			}
			parameter.Type = arg.Conversion.From
		}
		if override {
			parameter.Modifiers = parameter.Modifiers&^ast.ParameterByRef | ast.ParameterByVal
		}
		binding.Parameter = &parameter
		call.Arguments[i] = &binding
	}
	if bindings == nil {
		return r, nil, true
	}
	if _, valid := ir.ExternalCallSignature(x, bindings, b.program.Records); !valid {
		message := "Declare argument specialization requires a supported native representation"
		if ir.HasExternalAny(x) {
			message = "Declare As Any arguments require supported scalar, ANSI String, scalar Variant, Object, ByRef UDT or scalar/String/scalar-Variant/Object/record array representations"
		}
		b.unsupported(r.Node, message)
		return r, nil, false
	}
	return &call, bindings, true
}

func (b *procedureBuilder) externalAnyType(arg *checker.ArgumentBinding) (ir.ExternalType, bool) {
	actual := arg.Conversion.From
	element := actual
	if element.Kind == checker.TypeArray {
		element = element.ElementType
	}
	switch element.Kind {
	case checker.TypeLongPtr:
		return ir.ExternalType{Kind: ir.ExternalLongPtr}, true
	case checker.TypeLongLong:
		return ir.ExternalType{Kind: ir.ExternalLongLong}, true
	case checker.TypeClass:
		if arg.Parameter.IsByRef() && !arg.ExternalByVal {
			if actual.Kind == checker.TypeArray {
				b.unsupported(arg.Expression, "Declare As Any ByRef class arrays")
				return ir.ExternalType{}, false
			}
			t := b.scalar(arg.Expression, actual, false)
			return ir.ExternalType{Kind: ir.ExternalInterface, Type: t}, ir.IsObject(t)
		}
		return ir.ExternalType{Type: ir.Type{Scalar: ir.Object}}, true
	case checker.TypeBoolean, checker.TypeByte, checker.TypeInteger, checker.TypeLong, checker.TypeSingle, checker.TypeDouble, checker.TypeCurrency, checker.TypeDate, checker.TypeString, checker.TypeVariant, checker.TypeObject, checker.TypeStructure:
		return ir.ExternalType{Type: b.scalar(arg.Expression, element, false)}, true
	default:
		b.unsupported(arg.Expression, "Declare As Any marshalling for "+actual.String())
		return ir.ExternalType{}, false
	}
}

// Intern concrete signatures at the call site; wildcard bindings never enter
// the instruction stream.
func (l *lowerer) internDeclare(origin ir.ExternalID, bindings []ir.ExternalArgument) ir.ExternalID {
	if len(bindings) == 0 {
		return origin
	}
	if l.externalInstances == nil {
		l.externalInstances = make(map[ir.ExternalID][]ir.ExternalID)
	}
	for _, id := range l.externalInstances[origin] {
		if slices.Equal(l.program.Externals[id-1].AnyBindings, bindings) {
			return id
		}
	}
	signature, _ := ir.ExternalCallSignature(l.program.Externals[origin-1], bindings, l.program.Records)
	signature.ID = ir.ExternalID(len(l.program.Externals) + 1)
	signature.Name = fmt.Sprintf("%s$any%d", signature.Name, signature.ID)
	signature.Alias = ir.ExternalEntryName(l.program.Externals[origin-1])
	signature.AnyOrigin = origin
	signature.AnyBindings = append([]ir.ExternalArgument(nil), bindings...)
	l.program.Externals = append(l.program.Externals, signature)
	l.externalInstances[origin] = append(l.externalInstances[origin], signature.ID)
	return signature.ID
}
