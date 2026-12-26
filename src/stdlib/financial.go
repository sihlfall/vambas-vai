package stdlib

var financialFunctions = [...]Function{
	{ID: Rate, Call: TypedCall, Module: "Financial", Name: "Rate", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("NPer"), double("Pmt"), double("PV"), optional("FV", Literal{}), optional("Due", Literal{}), optional("Guess", Literal{})}, Section: "6.1.2.6.1.11"},
	{ID: NPV, Call: TypedCall, Module: "Financial", Name: "NPV", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("Rate"), doubleArrayReference("ValueArray")}, Section: "6.1.2.6.1.7"},
	{ID: IRR, Call: TypedCall, Module: "Financial", Name: "IRR", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{doubleArrayReference("ValueArray"), optional("Guess", Literal{})}, Section: "6.1.2.6.1.4"},
	{ID: MIRR, Call: TypedCall, Module: "Financial", Name: "MIRR", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{doubleArrayReference("ValueArray"), double("Finance_Rate"), double("Reinvest_Rate")}, Section: "6.1.2.6.1.5"},
	{ID: FV, Call: TypedCall, Module: "Financial", Name: "FV", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("Rate"), double("NPer"), double("Pmt"), optional("PV", Literal{}), optional("Due", Literal{})}, Section: "6.1.2.6.1.2"},
	{ID: PV, Call: TypedCall, Module: "Financial", Name: "PV", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("Rate"), double("NPer"), double("Pmt"), optional("FV", Literal{}), optional("Due", Literal{})}, Section: "6.1.2.6.1.10"},
	{ID: Pmt, Call: TypedCall, Module: "Financial", Name: "Pmt", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("Rate"), double("NPer"), double("PV"), optional("FV", Literal{}), optional("Due", Literal{})}, Section: "6.1.2.6.1.8"},
	{ID: NPer, Call: TypedCall, Module: "Financial", Name: "NPer", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("Rate"), double("Pmt"), double("PV"), optional("FV", Literal{}), optional("Due", Literal{})}, Section: "6.1.2.6.1.6"},
	{ID: IPmt, Call: TypedCall, Module: "Financial", Name: "IPmt", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("Rate"), double("Per"), double("NPer"), double("PV"), optional("FV", Literal{}), optional("Due", Literal{})}, Section: "6.1.2.6.1.3"},
	{ID: PPmt, Call: TypedCall, Module: "Financial", Name: "PPmt", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("Rate"), double("Per"), double("NPer"), double("PV"), optional("FV", Literal{}), optional("Due", Literal{})}, Section: "6.1.2.6.1.9"},
	{ID: SLN, Call: TypedCall, Module: "Financial", Name: "SLN", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("Cost"), double("Salvage"), double("Life")}, Section: "6.1.2.6.1.12"},
	{ID: SYD, Call: TypedCall, Module: "Financial", Name: "SYD", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("Cost"), double("Salvage"), double("Life"), double("Period")}, Section: "6.1.2.6.1.13"},
	{ID: DDB, Call: TypedCall, Module: "Financial", Name: "DDB", Result: Type{Kind: TypeDouble},
		Parameters: []Parameter{double("Cost"), double("Salvage"), double("Life"), double("Period"), optional("Factor", Literal{})}, Section: "6.1.2.6.1.1"},
}

func double(name string) Parameter { return Parameter{Name: name, Type: Type{Kind: TypeDouble}} }

func doubleArrayReference(name string) Parameter {
	return Parameter{Name: name, Type: Type{Kind: TypeDouble, Array: true}, ByRef: true}
}
