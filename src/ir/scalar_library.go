package ir

import "sihlfall.ch/vambas-vai/stdlib"

var scalarLibraryKinds = map[Scalar]stdlib.TypeKind{Boolean: stdlib.TypeBoolean, Byte: stdlib.TypeByte,
	Integer: stdlib.TypeInteger, Long: stdlib.TypeLong, LongLong: stdlib.TypeLongLong,
	LongPtr: stdlib.TypeLongPtr, Single: stdlib.TypeSingle,
	Double: stdlib.TypeDouble, Currency: stdlib.TypeCurrency, Date: stdlib.TypeDate, String: stdlib.TypeString}

func scalarLibraryType(kind stdlib.TypeKind) Type {
	for scalar, language := range scalarLibraryKinds {
		if kind == language {
			return Type{Scalar: scalar}
		}
	}
	return Type{}
}

func ScalarLibraryParameter(id stdlib.MemberID, index int) Type {
	return scalarLibraryType(stdlib.ScalarParameter(id, index))
}

// LookupScalarLibrary validates a typed operand, independently of the snapshot
// ABI. The result has no Variant boxing and every operation has a checked edge.
func LookupScalarLibrary(id stdlib.MemberID, input Type) (Type, bool) {
	if input.Form != Value || input.Class != 0 || input.Record != 0 || input.Builtin != 0 {
		return Type{}, false
	}
	kind, ok := stdlib.ScalarResult(id, scalarLibraryKinds[input.Scalar])
	if ok {
		return scalarLibraryType(kind), true
	}
	return Type{}, false
}
