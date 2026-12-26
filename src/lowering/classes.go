package lowering

import (
	"regexp"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/typelib"
)

func (l *lowerer) declareLifecycle(file *ast.SourceFile, node *ast.Node, p *ir.Procedure) {
	d := node.AsFunctionDeclaration()
	name := identifiers.Fold(d.Name().AsIdentifier().Text)
	class := &l.program.Classes[p.Class-1]
	prefix := "class_"
	switch file.ModuleKind {
	case ast.ModuleKindUserControl:
		prefix = "usercontrol_"
	case ast.ModuleKindPropertyPage:
		prefix = "propertypage_"
	}
	switch name {
	case "vambasinitialize":
		if file.HostedUserControl {
			class.Initialize = p.ID
		}
	case "vambasterminate":
		if file.HostedUserControl {
			class.Terminate = p.ID
		}
	case prefix + "initialize", prefix + "terminate":
		if node.Kind != ast.KindSubDeclaration || len(nodes(d.Parameters)) != 0 {
			l.unsupported(node, "lifecycle handlers must be parameterless Subs")
		}
		if name == prefix+"initialize" {
			// VambasInitialize calls the handler of a hosted UserControl.
			if !file.NativePropertyPage && !file.HostedUserControl {
				class.Initialize = p.ID
			}
		} else if !file.HostedUserControl {
			class.Terminate = p.ID
		}
	default:
		if file.NativePropertyPage && (name == "propertypage_selectionchanged" || name == "propertypage_applychanges") {
			return // The property-page host calls these checked entry points.
		}
		if file.NativePropertyPage && name == "propertypage_editproperty" {
			parameters := nodes(d.Parameters)
			if node.Kind != ast.KindSubDeclaration || len(parameters) != 1 ||
				!parameters[0].AsParameterDeclaration().IsByRef() ||
				parameters[0].AsParameterDeclaration().Modifiers&(ast.ParameterOptional|ast.ParameterParamArray) != 0 ||
				l.checker.GetTypeAtLocation(parameters[0]).Kind != checker.TypeString {
				l.unsupported(node, "PropertyPage_EditProperty requires a ByRef String parameter")
			}
			return
		}
		if file.HostedUserControl {
			count := 0
			switch name {
			case "usercontrol_initproperties", "usercontrol_resize", "usercontrol_show", "usercontrol_hide":
			case "usercontrol_readproperties", "usercontrol_writeproperties", "usercontrol_ambientchanged":
				count = 1
			default:
				count = -1
			}
			if count >= 0 {
				if node.Kind != ast.KindSubDeclaration || len(nodes(d.Parameters)) != count {
					l.unsupported(node, "invalid hosted UserControl lifecycle handler "+d.Name().AsIdentifier().Text)
				} else if name == "usercontrol_ambientchanged" {
					parameter := d.Parameters.Nodes[0]
					if !parameter.AsParameterDeclaration().IsByRef() ||
						parameter.AsParameterDeclaration().Modifiers&ast.ParameterOptional != 0 ||
						l.checker.GetTypeAtLocation(parameter).Kind != checker.TypeString {
						l.unsupported(node, "UserControl_AmbientChanged requires a ByRef String parameter")
					}
				}
				return
			}
			if strings.HasPrefix(name, prefix) {
				for _, handler := range l.checker.GetEventHandlers() {
					if handler.Handler == node {
						field := handler.Field.AsVariableDeclaration().Name.AsIdentifier().Text
						if file.DesignerEventNames[ast.SymbolNameKey(field)] == "UserControl" {
							return
						}
					}
				}
			}
		}
		if file.ModuleKind.IsControlComponent() && strings.HasPrefix(name, prefix) {
			l.unsupported(node, "VB6 control lifecycle handler "+d.Name().AsIdentifier().Text)
		}
	}
}

var nativePrefix = regexp.MustCompile(`^[a-z_][a-z_0-9]*$`)

type classField struct {
	class ir.ClassID
	index uint32
}

func (l *lowerer) declareClassIdentities(files []*ast.SourceFile) {
	prefixes := make(map[string]bool)
	l.classes = make(map[*ast.Symbol]ir.ClassID)
	l.classFields = make(map[*ast.Symbol]classField)
	for _, file := range files {
		if file.NativePrefix != "" {
			prefix := strings.ToLower(file.NativePrefix)
			if file.ModuleKind != ast.ModuleKindClass || !nativePrefix.MatchString(prefix) || prefixes[prefix] {
				l.unsupported(file.AsNode(), "native class requires a unique C identifier prefix")
			}
			prefixes[prefix] = true
		}
		if (file.NativeIID != "" || file.NativeMissingArgumentError) && file.NativePrefix == "" {
			l.unsupported(file.AsNode(), "native interface attributes require a native class")
		}
		if file.ModuleKind != ast.ModuleKindClass && !file.ModuleKind.IsControlComponent() && !file.NativeForm {
			continue
		}
		id := ir.ClassID(len(l.program.Classes) + 1)
		l.classes[file.Symbol] = id
		l.program.Classes = append(l.program.Classes, ir.ClassDefinition{ID: id, Name: file.ModuleName, Source: source(file.AsNode()), NativePrefix: strings.ToLower(file.NativePrefix)})
		if file.NativeIID != "" {
			iid, err := typelib.GUIDBytes(file.NativeIID)
			if err != nil || iid == ([16]byte{}) || file.NativePrefix == "" {
				l.unsupported(file.AsNode(), "native interface requires a native class and a valid IID")
			} else {
				l.program.Classes[id-1].NativeIID = iid
			}
		}
		if entry, ok := l.referenceTypes[file]; ok {
			iid, err := typelib.GUIDBytes(entry.IID)
			if err != nil {
				l.unsupported(file.AsNode(), err.Error())
			}
			clsid, err := typelib.GUIDBytes(entry.CLSID)
			if err != nil {
				l.unsupported(file.AsNode(), err.Error())
			}
			l.program.Classes[id-1].COM = &ir.COMClass{IID: iid, CLSID: clsid, VTableSlots: entry.VTableSlots}
			if entry.SourceIID != "" && len(entry.Events) != 0 {
				sourceIID, err := typelib.GUIDBytes(entry.SourceIID)
				if err != nil {
					l.unsupported(file.AsNode(), err.Error())
				}
				l.program.Classes[id-1].COMEvents = &ir.COMEventABI{IID: sourceIID, Version: 4}
			}
		}
	}
}

func (l *lowerer) declareClassFields(files []*ast.SourceFile) {
	for _, file := range files {
		id := l.classes[file.Symbol]
		if id == 0 {
			continue
		}
		class := &l.program.Classes[id-1]
		for _, statement := range nodes(file.Statements) {
			if statement.Flags&ast.NodeFlagsDesignerDeclarationOnly != 0 || statement.Kind != ast.KindVariableStatement || statement.AsVariableStatement().Keyword == ast.KindCONST {
				continue
			}
			for _, node := range nodes(statement.AsVariableStatement().DeclarationList.AsVariableDeclarationList().Declarations) {
				d := node.AsVariableDeclaration()
				if d.Initializer != nil {
					l.unsupported(node, "explicitly initialized class fields")
				}
				t := l.scalar(node, l.checker.GetTypeOfSymbol(node.Symbol), false)
				declared := l.checker.GetTypeOfSymbol(node.Symbol)
				field := ir.RecordField{Name: d.Name.AsIdentifier().Text, Type: t, Source: source(node), AutoClass: l.autoClass(node), AutoNew: l.autoNew(node), Class: l.classes[declared.Symbol], Builtin: virtualClass(declared.Symbol), Public: file.Symbol.Exports.Lookup(d.Name.AsIdentifier().Text) == node.Symbol}
				field.WithEvents = d.WithEvents != nil
				if memberID, ok := l.checker.GetMemberID(node.Symbol); ok {
					field.MemberID = &memberID
				}
				field.Bounds = l.arrayBounds(node)
				l.classFields[node.Symbol] = classField{class: id, index: uint32(len(class.Fields))}
				class.Fields = append(class.Fields, field)
			}
		}
	}
}

func (b *procedureBuilder) declareInvocation(sig *checker.Signature) {
	decl := b.procedure.Source.Node.AsFunctionDeclaration()
	if b.procedure.Class == 0 {
		return
	}
	private := decl.Modifiers()&(ast.ModifierPrivate|ast.VisibiltiyFriend) != 0
	explicitNative := false
	methodGet := false
	for _, statement := range nodes(decl.Body.AsBlock().Statements) {
		if statement.Kind != ast.KindAttributeStatement {
			continue
		}
		attribute := statement.AsAttributeStatement()
		if attribute.Name.Kind != ast.KindPropertyAccessExpression {
			continue
		}
		name := attribute.Name.AsPropertyAccessExpression()
		if strings.EqualFold(name.Name.AsIdentifier().Text, "VB_Vambas_MethodGet") &&
			name.Expression.Kind == ast.KindIdentifier &&
			strings.EqualFold(name.Expression.AsIdentifier().Text, decl.Name().AsIdentifier().Text) {
			if len(attribute.Values.Nodes) != 1 || attribute.Values.Nodes[0].Kind != ast.KindTRUE {
				b.unsupported(statement, "native METHOD/PROPERTYGET attribute requires True")
			}
			methodGet = true
		}
		if strings.EqualFold(name.Name.AsIdentifier().Text, "VB_Vambas_Native") &&
			name.Expression.Kind == ast.KindIdentifier &&
			strings.EqualFold(name.Expression.AsIdentifier().Text, decl.Name().AsIdentifier().Text) {
			if len(attribute.Values.Nodes) != 1 || attribute.Values.Nodes[0].Kind != ast.KindTRUE {
				b.unsupported(statement, "native member attribute requires True")
			}
			explicitNative = true
		}
	}
	if methodGet && private {
		b.unsupported(b.procedure.Source.Node, "native METHOD/PROPERTYGET requires a public value method or getter")
	}
	if private && !explicitNative {
		return
	}
	kind := ir.InvokeMethod
	switch b.procedure.Source.Node.Kind {
	case ast.KindGetAccessor:
		kind = ir.InvokeGet
	case ast.KindLetAccessor:
		kind = ir.InvokeLet
	case ast.KindSetAccessor:
		kind = ir.InvokeSet
	}
	class := b.procedure.Class
	defaultMember := b.checker.GetDefaultMember(b.checker.GetTypeOfSymbol(b.program.Classes[class-1].Source.Node.Symbol))
	contract := &ir.InvocationSignature{Name: decl.Name().AsIdentifier().Text, Kind: kind, Default: defaultMember == b.procedure.Source.Node.Symbol}
	contract.MethodGet = methodGet
	contract.MissingArgumentError = ast.SourceFileOf(b.procedure.Source.Node).NativeMissingArgumentError
	if methodGet && (private || b.program.Classes[class-1].NativePrefix == "" || b.procedure.ReturnType.Scalar == ir.Void || kind != ir.InvokeMethod && kind != ir.InvokeGet) {
		b.unsupported(b.procedure.Source.Node, "native METHOD/PROPERTYGET requires a public value method or getter")
	}
	if memberID, ok := b.checker.GetMemberID(b.procedure.Source.Node.Symbol); ok {
		contract.MemberID = &memberID
	}
	enumerator := b.checker.GetEnumerationMember(b.checker.GetTypeOfSymbol(b.program.Classes[class-1].Source.Node.Symbol))
	contract.Enumeration = enumerator == b.procedure.Source.Node.Symbol && (kind == ir.InvokeMethod || kind == ir.InvokeGet)
	for i, p := range sig.Parameters {
		parameter := ir.InvocationParameter{Name: p.Name, Type: b.scalar(p.Declaration, p.Type, false), Class: b.classes[p.Type.Symbol], Builtin: virtualClass(p.Type.Symbol), ByRef: p.IsByRef(), Optional: p.Modifiers&ast.ParameterOptional != 0, ParamArray: p.Modifiers&ast.ParameterParamArray != 0}
		if (kind == ir.InvokeLet || kind == ir.InvokeSet) && i == len(sig.Parameters)-1 {
			parameter.ByRef = false
		}
		if parameter.Optional && !(p.Type.Kind == checker.TypeVariant && p.Default == nil) {
			helper := &ir.Procedure{ID: ir.ProcedureID(len(b.program.Procedures) + 1), Name: b.procedure.Name + ".$default." + p.Name, Source: source(p.Declaration), ReturnType: parameter.Type}
			d := &procedureBuilder{lowerer: b.lowerer, procedure: helper, slots: make(map[*ast.Symbol]ir.SlotID), types: make(map[ir.ValueID]ir.Type)}
			helper.ResultSlot = d.addSlot(p.Declaration, nil, "$result", parameter.Type, ir.FunctionResult, false)
			d.newStatement(p.Declaration)
			value := d.defaultArgument(p.Declaration, p)
			d.store(p.Declaration, helper.ResultSlot, value)
			d.statement.End = ir.Return
			parameter.Default = helper.ID
			b.program.Procedures = append(b.program.Procedures, helper)
		}
		contract.Parameters = append(contract.Parameters, parameter)
	}
	if !private {
		b.procedure.Invocation = contract
	}
	if prefix := b.program.Classes[class-1].NativePrefix; prefix != "" {
		for _, statement := range nodes(decl.Body.AsBlock().Statements) {
			if statement.Kind != ast.KindAttributeStatement {
				if explicitNative {
					b.unsupported(statement, "native member body must contain only attributes")
				}
				return
			}
		}
		kindName := map[ir.InvocationKind]string{ir.InvokeMethod: "method", ir.InvokeGet: "get", ir.InvokeLet: "let", ir.InvokeSet: "set"}[kind]
		b.procedure.NativeSymbol = "vbv_native_" + prefix + "_" + strings.ToLower(contract.Name) + "_" + kindName
	} else if explicitNative {
		b.unsupported(b.procedure.Source.Node, "native member requires a native class")
	}
}

func (b *procedureBuilder) classOperation(n *ast.Node, op ir.Op, class ir.ClassID, effects ir.Effects, args ...ir.ValueID) ir.ValueID {
	t := ir.Type{Scalar: ir.Object}
	switch op {
	case ir.OpClassNew:
		t = ir.InstanceOf(class)
		if c := b.program.Classes[class-1]; c.COM != nil {
			if c.COM.CLSID == ([16]byte{}) {
				b.unsupported(n, "New on a noncreatable imported interface")
			}
			t = ir.ViewOf(class)
		}
	case ir.OpClassCheck:
		t = ir.InstanceOf(class)
	case ir.OpInterfaceCheck:
		t = ir.ViewOf(class)
	case ir.OpClassCast, ir.OpClassCastMove:
		if class != 0 {
			t = ir.ViewOf(class)
			if from := b.types[args[0]]; from == t || ir.ObjectWidens(from, t) {
				copyOp := ir.OpObjectCopy
				if op == ir.OpClassCastMove {
					copyOp = ir.OpObjectMove
				}
				return b.emit(ir.Instruction{Op: copyOp, Type: t, Effects: ir.ManagesLifetime, Args: args, Source: source(n)})
			}
		}
	}
	if op == ir.OpClassCheck || op == ir.OpInterfaceCheck {
		if from := b.types[args[0]]; from == t || ir.ObjectWidens(from, t) {
			return args[0]
		}
	}
	if effects&ir.MayRaise != 0 {
		t = ir.ResultOf(t)
	}
	id := b.emit(ir.Instruction{Op: op, Class: class, Type: t, Effects: effects, Args: args, Source: source(n)})
	if t.IsResult() {
		t = ir.SuccessType(t)
		return b.emit(ir.Instruction{Op: ir.OpTry, Type: t, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
	}
	return id
}

func (b *procedureBuilder) me(n *ast.Node) ir.ValueID {
	if b.procedure.Receiver == 0 {
		b.unsupported(n, "Me outside an instance member")
		return 0
	}
	return b.load(n, b.procedure.Receiver)
}

func (b *procedureBuilder) isClassField(s *checker.Storage) bool {
	return s != nil && s.Kind == checker.StorageVariable && b.classFields[s.Symbol].class != 0
}

// projectDesignerControl selects the concrete receiver of a checked UserControl
// member. The extender is the value of the designer expression itself.
func (b *procedureBuilder) projectDesignerControl(n *ast.Node, value ir.ValueID, receiver *ast.Node, class ir.ClassID) ir.ValueID {
	hosted := b.checker.GetTypeAtLocation(receiver).HostedControl
	if hosted != nil && b.classes[hosted.Symbol] == class {
		return b.classOperation(n, ir.OpClassCast, class, ir.MayRaise|ir.ManagesLifetime, value)
	}
	return value
}

func (b *procedureBuilder) classFieldReference(n *ast.Node, s *checker.Storage) ir.ValueID {
	field := b.classFields[s.Symbol]
	var receiver ir.ValueID
	if s.Receiver != nil || s.WithTarget != nil {
		receiver = b.objectReceiver(n, s.Receiver, s.WithTarget)
	} else {
		receiver = b.me(n)
	}
	if accessors := b.interfaceFields[s.Symbol]; accessors != nil && (s.Receiver != nil || s.WithTarget != nil) {
		return b.interfaceFieldReference(n, receiver, accessors)
	}
	base := s.Receiver
	if s.WithTarget != nil {
		base = s.WithTarget.AsWithStatement().Expression
	}
	receiver = b.projectDesignerControl(n, receiver, base, field.class)
	proof := b.classOperation(n, ir.OpClassCheck, field.class, ir.MayRaise, receiver)
	t := b.program.Classes[field.class-1].Fields[field.index].Type
	t.Form = ir.Reference
	ref := b.emit(ir.Instruction{Op: ir.OpClassFieldRef, Class: field.class, Field: field.index, Type: t, Args: []ir.ValueID{proof}, Source: source(n)})
	if b.referenceObjects == nil {
		b.referenceObjects = make(map[ir.ValueID][]ir.ValueID)
	}
	b.referenceObjects[ref] = []ir.ValueID{receiver}
	f := b.program.Classes[field.class-1].Fields[field.index]
	if f.WithEvents {
		if b.eventReferences == nil {
			b.eventReferences = make(map[ir.ValueID]ir.Instruction)
		}
		b.eventReferences[ref] = ir.Instruction{Class: field.class, Field: field.index, Args: []ir.ValueID{proof}}
	}
	if f.AutoClass != 0 || f.AutoNew != 0 {
		b.setAutoReference(ref, f.AutoClass, f.AutoNew)
	}
	return ref
}

type autoReference struct {
	class   ir.ClassID
	builtin uint8
}

func (b *procedureBuilder) setAutoReference(ref ir.ValueID, class ir.ClassID, builtin uint8) {
	if b.autoReferences == nil {
		b.autoReferences = make(map[ir.ValueID]autoReference)
	}
	b.autoReferences[ref] = autoReference{class, builtin}
}

// A reference captured across statement boundaries must keep its instance
// alive until after any array locks or With addresses have been released.
func (b *procedureBuilder) retainReferenceObjects(n *ast.Node, ref ir.ValueID) []ir.SlotID {
	var slots []ir.SlotID
	for _, owner := range b.referenceObjects[ref] {
		slot := b.addSlot(n, nil, "$field.owner", ir.Type{Scalar: ir.Object}, ir.LoopState, false)
		b.storeCopy(n, slot, owner)
		slots = append(slots, slot)
	}
	return slots
}
