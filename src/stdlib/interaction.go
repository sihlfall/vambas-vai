package stdlib

var interactionFunctions = [...]Function{
	{ID: LoadResData, Call: SnapshotCall, Module: "Interaction", Name: "LoadResData", Result: Type{Kind: TypeVariant},
		Parameters: []Parameter{variant("Index"), variant("Format")}, Section: "VB6 LoadResData"},
	{ID: Beep, Call: TypedCall, Module: "Interaction", Name: "Beep", Result: Type{Kind: TypeVoid}, Section: "Beep statement"},
	{ID: Shell, Call: SnapshotCall, Module: "Interaction", Name: "Shell", Result: Type{Kind: TypeDouble}, Parameters: []Parameter{variant("PathName"), optional("WindowStyle", number("2"))}, Section: "6.1.2.8.1.15"},
	{ID: AppActivate, Call: SnapshotCall, Module: "Interaction", Name: "AppActivate", Result: Type{Kind: TypeVoid}, Parameters: []Parameter{variant("Title"), optional("Wait", number("0"))}, Section: "AppActivate statement"},
	{ID: Command, Call: SnapshotCall, Module: "Interaction", Name: "Command", Result: Type{Kind: TypeVariant}, Section: "6.1.2.8.1.3"},
	{ID: CommandString, Call: SnapshotCall, Module: "Interaction", Name: "Command$", Result: Type{Kind: TypeString}, Section: "6.1.2.8.1.3"},
	{ID: Environ, Call: SnapshotCall, Module: "Interaction", Name: "Environ", Result: Type{Kind: TypeVariant}, Parameters: []Parameter{variant("Key")}, Section: "6.1.2.8.1.6"},
	{ID: EnvironString, Call: SnapshotCall, Module: "Interaction", Name: "Environ$", Result: Type{Kind: TypeString}, Parameters: []Parameter{variant("Key")}, Section: "6.1.2.8.1.6"},
	{ID: DoEvents, Call: SnapshotCall, Module: "Interaction", Name: "DoEvents", Result: Type{Kind: TypeInteger}, Section: "6.1.2.8.1.5"},
	{ID: MsgBox, Call: SnapshotCall, Module: "Interaction", Name: "MsgBox", Result: Type{Kind: TypeInteger}, Parameters: []Parameter{variant("Prompt"), optional("Buttons", number("0")), optional("Title", Literal{}), optional("HelpFile", Literal{}), optional("Context", Literal{})}, Section: "6.1.2.8.1.13"},
	{ID: InputBox, Call: SnapshotCall, Module: "Interaction", Name: "InputBox", Result: Type{Kind: TypeString}, Parameters: inputBoxParameters(), Section: "6.1.2.8.1.12"},
	{ID: InputBoxString, Call: SnapshotCall, Module: "Interaction", Name: "InputBox$", Result: Type{Kind: TypeString}, Parameters: inputBoxParameters(), Section: "6.1.2.8.1.12"},
	{ID: Partition, Call: SnapshotCall, Module: "Interaction", Name: "Partition", Result: Type{Kind: TypeVariant}, Parameters: []Parameter{variant("Number"), variant("Start"), variant("Stop"), variant("Interval")}, Section: "6.1.2.8.1.14"},
	{ID: Choose, Call: VariadicCall, Module: "Interaction", Name: "Choose", Result: Type{Kind: TypeVariant}, Parameters: []Parameter{{Name: "Index", Type: Type{Kind: TypeSingle}}, {Name: "Choice", Type: Type{Kind: TypeVariant, Array: true}, ParamArray: true}}, Section: "6.1.2.8.1.2"},
	{ID: Switch, Call: VariadicCall, Module: "Interaction", Name: "Switch", Result: Type{Kind: TypeVariant}, Parameters: []Parameter{{Name: "VarExpr", Type: Type{Kind: TypeVariant, Array: true}, ParamArray: true}}, Section: "6.1.2.8.1.16"},
	{ID: CreateObject, Call: TypedCall, Module: "Interaction", Name: "CreateObject", Result: Type{Kind: TypeObject},
		Parameters: []Parameter{{Name: "Class", Type: Type{Kind: TypeString}}, {Name: "ServerName", Type: Type{Kind: TypeString}, Optional: true, Default: text("")}}, Section: "6.1.2.8.1.4"},
	{ID: GetObject, Call: SnapshotCall, Module: "Interaction", Name: "GetObject", Result: Type{Kind: TypeObject},
		Parameters: []Parameter{{Name: "PathName", Type: Type{Kind: TypeVariant}, Optional: true}, {Name: "Class", Type: Type{Kind: TypeVariant}, Optional: true}}, Section: "6.1.2.8.1.9"},
	// Specialized invocation preserves ParamArray references and runtime selectors.
	{ID: CallByName, Module: "Interaction", Name: "CallByName", Result: Type{Kind: TypeVariant},
		Parameters: []Parameter{{Name: "Object", Type: Type{Kind: TypeObject}}, {Name: "ProcName", Type: Type{Kind: TypeString}}, {Name: "CallType", Type: Type{Kind: TypeLong}}, {Name: "Args", Type: Type{Kind: TypeVariant, Array: true}, ParamArray: true}}, Section: "6.1.2.8"},
	{ID: IIf, Call: SnapshotCall, Module: "Interaction", Name: "IIf", Result: Type{Kind: TypeVariant},
		Parameters: []Parameter{variant("Expression"), variant("TruePart"), variant("FalsePart")}, Section: "6.1.2.8"},
}

func inputBoxParameters() []Parameter {
	return []Parameter{variant("Prompt"), optional("Title", Literal{}), optional("Default", text("")), optional("XPos", Literal{}), optional("YPos", Literal{}), optional("HelpFile", Literal{}), optional("Context", Literal{})}
}
