package stdlib

// Runtime singletons and opaque identity references use catalog declarations.
var classes = [...]Class{
	{ID: Debug, Name: "Debug", Singleton: true, Section: "Debug",
		Members: []ClassMember{{ID: DebugAssert, Name: "Assert", Kind: SubMember, Parameters: []Parameter{{Name: "BooleanExpression", Type: Type{Kind: TypeBoolean}}}, Section: "Debug.Assert"}}},
	// Native identity references only; external IUnknown calls require COM support.
	{ID: IUnknown, Name: "IUnknown", Section: "COM/IUnknown"},
	{ID: Err, Name: "Err", Section: "6.1.3.2", Singleton: true,
		Members: []ClassMember{
			{ID: ErrNumber, Name: "Number", Kind: VariableMember, Type: Type{Kind: TypeLong}, Section: "6.1.3.2"},
			{ID: ErrDescription, Name: "Description", Kind: VariableMember, Type: Type{Kind: TypeString}, Section: "6.1.3.2"},
			{ID: ErrSource, Name: "Source", Kind: VariableMember, Type: Type{Kind: TypeString}, Section: "6.1.3.2"},
			{ID: ErrHelpFile, Name: "HelpFile", Kind: VariableMember, Type: Type{Kind: TypeString}, Section: "6.1.3.2"},
			{ID: ErrHelpContext, Name: "HelpContext", Kind: VariableMember, Type: Type{Kind: TypeLong}, Section: "6.1.3.2"},
			{ID: ErrLastDllError, Name: "LastDllError", Kind: GetMember, Type: Type{Kind: TypeLong}, Section: "6.1.3.2"},
			{ID: ErrRaise, Name: "Raise", Kind: SubMember, Section: "6.1.3.2",
				Parameters: []Parameter{variant("Number"), optional("Source", Literal{}), optional("Description", Literal{}), optional("HelpFile", Literal{}), optional("HelpContext", Literal{})}},
			{ID: ErrClear, Name: "Clear", Kind: SubMember, Section: "6.1.3.2"},
		}},
}
