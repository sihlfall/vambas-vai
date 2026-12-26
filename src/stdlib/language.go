package stdlib

// Language built-ins outside the section 6 library inventory. Array uses eager
// Variant snapshots; the compiler supplies its module-dependent lower bound.
var languageFunctions = [...]Function{
	// Observe the object reference, never its default value or variable address.
	{ID: ObjPtr, Name: "ObjPtr", Result: Type{Kind: TypeLongPtr}, LanguageBuiltin: true,
		Parameters: []Parameter{{Name: "Ptr", Type: Type{Kind: TypeObject}}}},
	// The checker preserves the argument's native storage type, without boxing.
	{ID: VarPtr, Name: "VarPtr", Result: Type{Kind: TypeLongPtr}, LanguageBuiltin: true,
		Parameters: []Parameter{{Name: "Ptr", Type: Type{Kind: TypeVariant}, ByRef: true}}},
	// Pointer observation needs storage-aware preparation, rather than a String
	// value snapshot that would observe a copy of the caller's buffer.
	{ID: StrPtr, Name: "StrPtr", Result: Type{Kind: TypeLongPtr}, LanguageBuiltin: true,
		Parameters: []Parameter{{Name: "Ptr", Type: Type{Kind: TypeString}}}},
	{ID: Array, Name: "Array", Call: VariadicCall, Result: Type{Kind: TypeVariant}, LanguageBuiltin: true,
		Parameters: []Parameter{{Name: "ArgList", Type: Type{Kind: TypeVariant, Array: true}, ParamArray: true}}},
	{ID: LBound, Name: "LBound", Result: Type{Kind: TypeLong}, LanguageBuiltin: true,
		Parameters: []Parameter{
			{Name: "ArrayName", Type: Type{Kind: TypeVariant}, ByRef: true},
			{Name: "Dimension", Type: Type{Kind: TypeLong}, Optional: true, Default: number("1")},
		}},
	{ID: UBound, Name: "UBound", Result: Type{Kind: TypeLong}, LanguageBuiltin: true,
		Parameters: []Parameter{
			{Name: "ArrayName", Type: Type{Kind: TypeVariant}, ByRef: true},
			{Name: "Dimension", Type: Type{Kind: TypeLong}, Optional: true, Default: number("1")},
		}},
}
