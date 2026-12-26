package checker

import (
	"math"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/typelib"
)

func (c *Checker) collectDefaultMembers(node *ast.Node, file *ast.SourceFile) {
	if node.Kind == ast.KindClassHeader || node.Kind == ast.KindDesignerHeader {
		return
	}
	if node.Kind == ast.KindAttributeStatement && file.ModuleKind.IsClass() {
		a := node.AsAttributeStatement()
		if a.Name.Kind == ast.KindPropertyAccessExpression {
			name := a.Name.AsPropertyAccessExpression()
			attribute := name.Name.AsIdentifier().Text
			if name.Expression != nil && name.Expression.Kind == ast.KindIdentifier && (identifiers.Equal(attribute, "VB_UserMemId") || identifiers.Equal(attribute, "VB_VarUserMemId")) {
				if len(a.Values.Nodes) != 1 {
					c.report(DiagnosticMemberID, node, "A member ID requires one integer literal")
					return
				}
				value, ok := memberID(a.Values.Nodes[0])
				if node.Parent == file.AsNode() && identifiers.Equal(attribute, "VB_UserMemId") {
					for _, event := range file.Statements.Nodes {
						if event.Kind != ast.KindEventDeclaration || !identifiers.Equal(event.AsEventDeclaration().Name.AsIdentifier().Text, name.Expression.AsIdentifier().Text) {
							continue
						}
						if !ok || math.Trunc(value) != value || value < math.MinInt32 || value > math.MaxInt32 || !typelib.EventDISPID(int32(value)) {
							c.report(DiagnosticMemberID, node, "An event member ID must be a nonnegative Long literal or a standard OLE event ID")
							return
						}
						if c.eventMemberIDs == nil {
							c.eventMemberIDs = make(map[*ast.Node]int32)
						}
						for other, id := range c.eventMemberIDs {
							if other == event && id != int32(value) || other != event && c.owners[other] == file && id == int32(value) {
								c.report(DiagnosticMemberID, node, "Event member IDs must be unique and consistent within a class")
								return
							}
						}
						c.eventMemberIDs[event] = int32(value)
						return
					}
				}
				member := file.Locals.Lookup(name.Expression.AsIdentifier().Text)
				if !ok || math.Trunc(value) != value || value < math.MinInt32 || value > math.MaxInt32 || !typelib.MemberDISPID(int32(value)) {
					c.report(DiagnosticMemberID, node, "A member ID must be a nonnegative Long literal, -4, or a standard OLE control ID")
					return
				}
				// Enumeration diagnostics retain their signature/public-member checks.
				if member == nil && value != -4 {
					c.report(DiagnosticMemberID, node, "A member ID must name a class member")
					return
				}
				if member != nil {
					variable := member.ValueDeclaration != nil && member.ValueDeclaration.Kind == ast.KindVariableDeclaration
					if variable != identifiers.Equal(attribute, "VB_VarUserMemId") || variable && value == -4 {
						c.report(DiagnosticMemberID, node, "Member ID attribute does not match the member kind")
						return
					}
					if previous, exists := c.memberIDs[member]; exists && previous != int32(value) {
						c.report(DiagnosticMemberID, node, "Accessors of a property must share one member ID")
						return
					}
					if value != 0 && value != -4 && file.Symbol.Exports.Lookup(member.Name) == member {
						for other, id := range c.memberIDs {
							if other != member && other.Parent == member.Parent && id == int32(value) && file.Symbol.Exports.Lookup(other.Name) == other {
								c.report(DiagnosticMemberID, node, "Public member IDs must be unique within a class")
								return
							}
						}
					}
					c.memberIDs[member] = int32(value)
				}
				if ok && value == -4 {
					c.enumerationNodes[file.Symbol] = append(c.enumerationNodes[file.Symbol], node)
				}
				if ok && value == 0 && member != nil {
					if previous := c.defaults[file.Symbol]; previous != nil && previous != member {
						c.defaultConflicts[file.Symbol] = true
					} else {
						c.defaults[file.Symbol] = member
					}
				}
			}
		}
	}
	node.ForEachChild(func(child *ast.Node) bool { c.collectDefaultMembers(child, file); return false })
}

// GetMemberID returns an explicit source attribute, shared by property accessors.
// Automatic public DISPIDs are assigned later, after all exported groups exist.
func (c *Checker) GetMemberID(symbol *ast.Symbol) (int32, bool) {
	id, ok := c.memberIDs[symbol]
	return id, ok
}
func (c *Checker) GetEventMemberID(event *ast.Node) (int32, bool) {
	id, ok := c.eventMemberIDs[event]
	return id, ok
}

// Member IDs are literal attribute data, not evaluated source expressions.
func memberID(node *ast.Node) (float64, bool) {
	sign := 1.0
	if node.Kind == ast.KindPrefixUnaryExpression {
		u := node.AsPrefixUnaryExpression()
		if u.Operator == ast.KindMINUS {
			sign = -1
		} else if u.Operator != ast.KindPLUS {
			return 0, false
		}
		node = u.Operand
	}
	if node.Kind != ast.KindNumericLiteral {
		return 0, false
	}
	value, ok := constantNumber(node.AsNumericLiteral().Text)
	return sign * value, ok
}

func (c *Checker) checkEnumerationMembers() {
	// Iterate source files, rather than maps, to keep diagnostics deterministic.
	for _, file := range c.files {
		var selected *ast.Symbol
		valid := true
		for _, node := range c.enumerationNodes[file.Symbol] {
			name := node.AsAttributeStatement().Name.AsPropertyAccessExpression().Expression.AsIdentifier().Text
			member := file.Locals.Lookup(name)
			var decl *ast.Node
			if member != nil {
				if member.ValueDeclaration.Kind == ast.KindFunctionDeclaration {
					decl = member.ValueDeclaration
				} else {
					decl = ast.PropertyAccessor(member, ast.KindGetAccessor)
				}
			}
			if decl == nil || decl.AsFunctionDeclaration().Modifiers()&(ast.ModifierPrivate|ast.VisibiltiyFriend) != 0 {
				c.report(DiagnosticEnumerationMember, node, "An enumeration member must be a public Function or Property Get")
				valid = false
				continue
			}
			sig := c.signatureOfDeclaration(decl)
			if len(sig.Parameters) != 0 || !object(sig.ReturnType.Kind) {
				c.report(DiagnosticEnumerationMember, node, "An enumeration member must take no parameters and return an object")
				valid = false
			}
			if selected != nil && selected != member {
				c.report(DiagnosticEnumerationMember, node, "A class cannot have more than one enumeration member")
				valid = false
			}
			selected = member
		}
		if valid {
			c.enumeration[file.Symbol] = selected
		}
	}
}

// GetEnumerationMember returns the validated DISPID_NEWENUM member. Names alone
// do not make a class enumerable. The completed checker is immutable.
func (c *Checker) GetEnumerationMember(t *Type) *ast.Symbol {
	if t == nil {
		return nil
	}
	if t.HostedControl != nil {
		t = t.HostedControl
	}
	if t.Symbol != nil && t.Symbol.EnumerationMember != nil {
		return t.Symbol.EnumerationMember
	}
	return c.enumeration[t.Symbol]
}

func (c *Checker) GetDefaultMember(t *Type) *ast.Symbol {
	if t == nil {
		return nil
	}
	if t.HostedControl != nil {
		t = t.HostedControl
	}
	if c.defaultConflicts[t.Symbol] {
		return nil
	}
	if t.Symbol != nil && t.Symbol.DefaultMember != nil {
		return t.Symbol.DefaultMember
	}
	return c.defaults[t.Symbol]
}

func (c *Checker) memberReceiver(node *ast.Node) *ast.Node {
	m := node.AsPropertyAccessExpression()
	if m.Expression != nil {
		return m.Expression
	}
	if m.WithTarget != nil {
		return m.WithTarget.AsWithStatement().Expression
	}
	return nil
}

func (c *Checker) memberType(node *ast.Node) *Type {
	m := node.AsPropertyAccessExpression()
	receiver := c.memberReceiver(node)
	if receiver == nil {
		return c.intrinsic[TypeError]
	}
	if m.OperatorToken.Kind == ast.KindEXCLAMATIONPOINT {
		c.types[m.Name] = c.intrinsic[TypeString]
		return c.application(node, receiver, c.typeOfNode(receiver), []*ast.Node{m.Name})
	}
	if c.symbols[node] != nil {
		return c.typeOfReference(node)
	}
	t := c.typeOfNode(receiver)
	if t.Kind == TypeStructure {
		if symbol := t.Symbol.Members.Lookup(m.Name.AsIdentifier().Text); symbol != nil {
			c.symbols[node], c.symbols[m.Name] = symbol, symbol
			return c.typeOfReference(node)
		}
		if !c.boundErrors[m.Name] && !c.boundErrors[node] {
			c.report(DiagnosticMember, m.Name, "This user-defined type has no member with this name")
		}
		return c.intrinsic[TypeError]
	}
	control := t.Kind == TypeClass && ast.IsVBControl(t.Symbol)
	if t.Kind == TypeClass && !control {
		name := m.Name.AsIdentifier().Text
		var symbol *ast.Symbol
		if t.HostedControl != nil {
			symbol = designerControlMember(t, name)
		}
		if symbol == nil {
			if ast.SourceFileOf(t.Symbol.ValueDeclaration) == c.owners[node] {
				symbol = t.Symbol.Members.Lookup(name)
			} else {
				symbol = t.Symbol.Exports.Lookup(name)
			}
		}
		if symbol != nil && symbol.Flags&(ast.SymbolFlagsRegularEnum|ast.SymbolFlagsEnumMember|ast.SymbolFlagsUserDefinedType) == 0 {
			c.symbols[node], c.symbols[m.Name] = symbol, symbol
			return c.typeOfReference(node)
		}
		file := ast.SourceFileOf(t.Symbol.ValueDeclaration)
		if file != nil && file.ImportedDispatch &&
			c.imported != nil && c.imported.AllowsImportedNameLookup(file, m.Name.AsIdentifier().Text) {
			r := &CallResolution{Kind: CallDynamic, Node: node, Target: node, Receiver: receiver,
				WithTarget: m.WithTarget, DispatchClass: t.Symbol, ResultType: c.intrinsic[TypeVariant], Valid: true, Deferred: true}
			c.calls[node] = r
			return r.ResultType
		}
		if !c.boundErrors[m.Name] && !c.boundErrors[node] {
			message := "No accessible member has this name"
			if file != nil && file.ImportedCOM && !file.ImportedDispatch {
				message = "Calls to vtable-only COM members are unsupported"
			}
			c.report(DiagnosticMember, m.Name, message)
		}
		return c.intrinsic[TypeError]
	}
	if control || t.Kind == TypeObject || t.Kind == TypeVariant || t.Kind == TypeUnknown {
		if calleeReference(node) {
			return c.intrinsic[TypeVariant]
		}
		// This is late-bound, not an implicit local or a fabricated signature.
		r := &CallResolution{Kind: CallDynamic, Node: node, Target: node, Receiver: receiver, WithTarget: m.WithTarget, ResultType: c.intrinsic[TypeVariant], Valid: true, Deferred: true}
		c.calls[node] = r
		if t.Kind == TypeUnknown {
			r.ResultType = t
		}
		return r.ResultType
	}
	if !c.boundErrors[m.Name] && !c.boundErrors[node] && t.Kind != TypeError {
		c.report(DiagnosticMember, m.Name, "The receiver has no members")
	}
	return c.intrinsic[TypeError]
}

func designerControlMember(t *Type, name string) *ast.Symbol {
	// VB6 reserves these designer properties even when the UserControl declares
	// a public member with the same name. Other names can select authored members.
	// See llvm/audits/vb6-control-dispatch/2026-12-25-vb6-designer-references.
	folded := identifiers.Fold(name)
	switch folded {
	case "name", "index", "tag", "object", "parent", "container",
		"left", "top", "width", "height", "visible", "tabindex", "tabstop",
		"tooltiptext", "whatsthishelpid", "helpcontextid", "dragmode", "dragicon",
		"move", "zorder", "drag", "setfocus":
		return t.Symbol.Exports.Lookup(name)
	}
	if t.HostedControl.Symbol != nil {
		if authored := t.HostedControl.Symbol.Exports.Lookup(name); authored != nil {
			return authored
		}
		file := ast.SourceFileOf(t.HostedControl.Symbol.ValueDeclaration)
		if folded == "enabled" || file != nil && file.DesignerExtenderMembers[folded] {
			return t.Symbol.Exports.Lookup(name)
		}
	}
	return nil
}

func (c *Checker) defaultSignature(node *ast.Node, t *Type, kind ast.Kind) (*Signature, *ast.Symbol) {
	symbol := c.GetDefaultMember(t)
	var decl *ast.Node
	if symbol != nil {
		if symbol.Flags&ast.SymbolFlagsFunction != 0 && (kind == ast.KindGetAccessor && symbol.ValueDeclaration.Kind == ast.KindFunctionDeclaration || kind == ast.KindSubDeclaration) {
			decl = symbol.ValueDeclaration
		} else {
			decl = ast.PropertyAccessor(symbol, kind)
		}
	}
	if decl == nil || decl.AsFunctionDeclaration().Modifiers()&ast.ModifierPrivate != 0 {
		c.report(DiagnosticDefaultMember, node, "The class has no unambiguous public default member for this operation")
		return nil, symbol
	}
	return c.signatureOfDeclaration(decl), symbol
}

// defaultResultGetter returns the parameterless default getter whose result an
// argument list applies to (MS-VBAL 5.6.13.1), when the default accessor for
// this operation accepts no index arguments. It returns nil when there are no
// arguments, or when the accessor itself can take them (including ParamArray).
func (c *Checker) defaultResultGetter(t *Type, kind ast.Kind, arguments int) (*Signature, *ast.Symbol) {
	if arguments == 0 || kind != ast.KindGetAccessor && kind != ast.KindLetAccessor && kind != ast.KindSetAccessor {
		return nil, nil
	}
	symbol := c.GetDefaultMember(t)
	if symbol == nil {
		return nil, nil
	}
	public := func(decl *ast.Node) bool {
		return decl != nil && decl.AsFunctionDeclaration().Modifiers()&ast.ModifierPrivate == 0
	}
	var getter *ast.Node
	if symbol.Flags&ast.SymbolFlagsFunction != 0 && symbol.ValueDeclaration.Kind == ast.KindFunctionDeclaration {
		getter = symbol.ValueDeclaration
	} else {
		getter = ast.PropertyAccessor(symbol, ast.KindGetAccessor)
	}
	if !public(getter) {
		return nil, nil
	}
	if kind != ast.KindGetAccessor {
		if setter := ast.PropertyAccessor(symbol, kind); public(setter) {
			sig := c.signatureOfDeclaration(setter)
			if len(sig.Parameters) > 1 {
				return nil, nil // The setter accepts index arguments itself.
			}
		}
	}
	sig := c.signatureOfDeclaration(getter)
	if len(sig.Parameters) != 0 {
		return nil, nil
	}
	return sig, symbol
}

// appendPrefix links an invocation that must complete before r. An existing
// prefix chain (for example a nested default-member result) stays in front.
func (c *Checker) appendPrefix(r, prefix *CallResolution) {
	if r == nil {
		return
	}
	for r.Prefix != nil {
		r = r.Prefix
	}
	r.Prefix = prefix
}

// designerControlArrayMember reports whether symbol is a generated control group
// or one of its members. The group's Property Let serves late-bound callers only.
func designerControlArrayMember(symbol *ast.Symbol) bool {
	file := ast.SourceFileOf(symbol.ValueDeclaration)
	return file != nil && file.DesignerControlArray
}

// controlArrayElement selects between the two getters of a control group. VB6
// evaluates group(i) to a reference that need not have a control yet. Checked
// member access uses the extender of a loaded control and raises 340 if missing.
func (c *Checker) controlArrayElement(node *ast.Node, symbol *ast.Symbol) *ast.Symbol {
	if symbol == nil || !designerControlArrayMember(symbol) || !identifiers.Equal(symbol.Name, "Item") {
		return symbol
	}
	file := ast.SourceFileOf(symbol.ValueDeclaration)
	typed := file.Symbol.Members.Lookup("VambasElement")
	if typed == nil || c.owners[node] == file {
		return symbol
	}
	if node.Parent != nil && node.Parent.Kind == ast.KindCallExpression && node.Parent.AsCallExpression().Expression == node {
		node = node.Parent
	}
	if objectReferenceContext(node) {
		return symbol
	}
	return typed
}

// controlArrayAccessor reports whether declaration is the internal getter that
// controlArrayElement selects for application code.
func controlArrayAccessor(declaration *ast.Node) bool {
	file := ast.SourceFileOf(declaration)
	return file != nil && file.DesignerControlArray && declaration.Kind == ast.KindGetAccessor &&
		identifiers.Equal(declaration.AsFunctionDeclaration().Name().AsIdentifier().Text, "VambasElement")
}

// objectReferenceContext reports whether node's object is passed on or compared
// without access to one of its members.
func objectReferenceContext(node *ast.Node) bool {
	for parent := node.Parent; parent != nil; node, parent = parent, parent.Parent {
		switch parent.Kind {
		case ast.KindParenthesizedExpression, ast.KindNamedArgument:
			continue
		case ast.KindSetStatement:
			return parent.AsLetStatement().RExpression == node
		case ast.KindLoadStatement, ast.KindUnloadStatement, ast.KindTypeOfExpression:
			return true
		case ast.KindBinaryExpression:
			return parent.AsBinaryExpression().OperatorToken.Kind == ast.KindIS
		case ast.KindCallExpression:
			return parent.AsCallExpression().Expression != node
		}
		return false
	}
	return false
}

// application resolves array indexing, class default-member invocation, or a
// late-bound application after any preceding procedure invocation has completed.
func (c *Checker) application(node, target *ast.Node, t *Type, args []*ast.Node) *Type {
	if t.Kind == TypeArray {
		return c.indexCall(node, target, t, args)
	}
	control := t.Kind == TypeClass && ast.IsVBControl(t.Symbol)
	if t.Kind == TypeClass && !control {
		kind := ast.KindGetAccessor
		if node.Parent != nil && node.Parent.Kind == ast.KindCallStatement {
			kind = ast.KindSubDeclaration
		}
		var rhs *ast.Node
		if statement := directAssignment(node); statement != nil {
			kind = ast.KindLetAccessor
			if statement.Kind == ast.KindSetStatement {
				kind = ast.KindSetAccessor
			}
			rhs = statement.AsLetStatement().RExpression
			if designerControlArrayMember(t.Symbol) {
				// The index selects the control. Assignment to the getter's
				// result then uses the control's own default property.
				kind = ast.KindGetAccessor
				rhs = nil
			} else if member := c.GetDefaultMember(t); len(args) != 0 &&
				member != nil && ast.PropertyAccessor(member, kind) == nil {
				// Likewise for co(1) = x and Set co(1) = x, where Item of a
				// Collection is read-only.
				kind = ast.KindGetAccessor
				rhs = nil
			}
		}
		if getter, member := c.defaultResultGetter(t, kind, len(args)); getter != nil {
			// The default member accepts no arguments, so they apply to its
			// result: obj(5) indexes a returned array, or applies the returned
			// object's default member, for reads and assignments alike.
			if c.defaultResults[t.Symbol] {
				c.report(DiagnosticDefaultMember, node, "Default-member evaluation is circular")
				c.calls[node] = &CallResolution{Kind: CallInvalid, Node: node, Target: target, Receiver: target, ResultType: c.intrinsic[TypeError]}
				return c.intrinsic[TypeError]
			}
			if c.defaultResults == nil {
				c.defaultResults = make(map[*ast.Symbol]bool)
			}
			c.defaultResults[t.Symbol] = true
			prefix := c.invocation(node, target, target, getter, nil, nil, member)
			if prefix.ResultType.Kind == TypeError {
				delete(c.defaultResults, t.Symbol)
				return prefix.ResultType
			}
			delete(c.calls, node)
			delete(c.resolved, node)
			result := c.application(node, target, getter.ReturnType, args)
			delete(c.defaultResults, t.Symbol)
			c.appendPrefix(c.calls[node], prefix)
			return result
		}
		sig, symbol := c.defaultSignature(node, t, kind)
		if element := c.controlArrayElement(node, symbol); element != symbol {
			sig, symbol = c.signatureOfDeclaration(ast.PropertyAccessor(element, ast.KindGetAccessor)), element
		}
		if sig != nil {
			return c.invocation(node, target, target, sig, args, rhs, symbol).ResultType
		}
		c.calls[node] = &CallResolution{Kind: CallInvalid, Node: node, Target: target, Receiver: target, ResultType: c.intrinsic[TypeError]}
		return c.intrinsic[TypeError]
	}
	if control || t.Kind == TypeObject || t.Kind == TypeVariant || t.Kind == TypeUnknown {
		result := c.intrinsic[TypeVariant]
		if t.Kind == TypeUnknown {
			result = t
		}
		r := &CallResolution{Kind: CallDynamic, Node: node, Target: target, Receiver: target, ResultType: result, Valid: true, Deferred: true}
		if member := ast.SkipParentheses(target); member != nil && member.Kind == ast.KindPropertyAccessExpression {
			if access := c.calls[member]; access != nil && access.DispatchClass != nil {
				target, r.Target, r.Receiver = member, member, access.Receiver
				r.DispatchClass, r.WithTarget = access.DispatchClass, access.WithTarget
			}
		}
		if node.Kind == ast.KindPropertyAccessExpression {
			r.WithTarget = node.AsPropertyAccessExpression().WithTarget
		}
		c.calls[node] = r
		for i, arg := range args {
			expr := arg
			if arg.Kind == ast.KindNamedArgument {
				expr = arg.AsNamedArgument().Expression
				if target.Kind != ast.KindPropertyAccessExpression || target.AsPropertyAccessExpression().OperatorToken.Kind != ast.KindDOT {
					c.callError(r, DiagnosticInvalidArgument, arg, "Named arguments require an explicit member name")
				}
			}
			binding := &ArgumentBinding{Argument: arg, Expression: expr, ParameterIndex: -1, ParamArrayIndex: -1, SourceIndex: i, Mode: ArgumentDeferred}
			if node.Kind == ast.KindPropertyAccessExpression && node.AsPropertyAccessExpression().OperatorToken.Kind == ast.KindEXCLAMATIONPOINT && arg == node.AsPropertyAccessExpression().Name {
				text := arg.AsIdentifier().Text
				binding.StringValue = &text
			}
			r.Arguments = append(r.Arguments, binding)
			if binding.StringValue == nil && (expr.Kind == ast.KindParenthesizedExpression || len(args) == 1 && implicitParentheses(node)) &&
				object(c.typeOfNode(expr).Kind) {
				if message := c.parenthesizedObjectError(c.typeOfNode(expr), c.intrinsic[TypeVariant]); expr.Kind == ast.KindNOTHING {
					c.callError(r, DiagnosticArgumentType, arg, parenthesizedNothingMessage)
				} else if message != "" {
					c.callError(r, DiagnosticArgumentType, arg, message)
				} else {
					c.argumentDefault(expr)
				}
			}
			// Late-bound arguments must also be representable as Variants.
			if t.Kind != TypeUnknown && binding.StringValue == nil {
				if argument := c.typeOfNode(expr); fixedStringArray(argument) {
					binding.Mode = ArgumentInvalid
					c.callError(r, DiagnosticArgumentType, arg, fixedStringArrayVariantMessage)
				} else if recordValue(argument) {
					binding.Mode = ArgumentInvalid
					c.callError(r, DiagnosticArgumentType, arg, recordVariantMessage)
				}
			}
		}
		return result
	}
	if t.Kind != TypeError {
		c.report(DiagnosticNotCallable, node, "This expression is neither callable nor an array or object")
	}
	c.calls[node] = &CallResolution{Kind: CallInvalid, Node: node, Target: target, ResultType: c.intrinsic[TypeError]}
	return c.intrinsic[TypeError]
}

func directAssignment(node *ast.Node) *ast.Node {
	if parent := node.Parent; parent != nil && (parent.Kind == ast.KindLetStatement || parent.Kind == ast.KindSetStatement) && parent.AsLetStatement().LExpression == node {
		return parent
	}
	return nil
}

// operandType is the type of an operand. The value of an Object is only known at
// run time, like that of a Variant.
func (c *Checker) operandType(node *ast.Node) *Type {
	t := c.simpleType(node)
	if t.Kind == TypeObject {
		return c.intrinsic[TypeVariant]
	}
	return t
}

// simpleType resolves a class default-value chain in a scalar evaluation context.
// The syntax's own type/symbol remains the object reference; the chain is separate.
func (c *Checker) simpleType(node *ast.Node) *Type { return c.defaultValueType(node, 0) }

// ParenthesisDefaults returns the number of default members that parentheses
// around an assigned value follow. VB6 leaves a Variant alone:
// llvm/audits/object-values/2026-12-24-vb6-wine-default-values.
func (c *Checker) ParenthesisDefaults(node *ast.Node) int {
	if node.Kind == ast.KindParenthesizedExpression && object(c.typeOfNode(ast.SkipParentheses(node)).Kind) {
		return 1
	}
	return 0
}

// assignedType is the type of the value that a Variant variable receives. The
// assignment follows one default member, besides that of parentheses, and keeps
// an object that it finds there. The count is what remains for run time.
func (c *Checker) assignedType(node *ast.Node) (*Type, int) {
	levels := 1 + c.ParenthesisDefaults(node)
	t := c.defaultValueType(node, levels)
	return t, levels - len(c.valueCalls[node])
}

// defaultValueType follows at most levels default members, or with 0 all of them.
func (c *Checker) defaultValueType(node *ast.Node, levels int) (t *Type) {
	if previous := c.valueTypes[node]; previous != nil {
		return previous
	}
	t = c.typeOfNode(node)
	defer func() { c.valueTypes[node] = t }()
	seen := make(map[*ast.Symbol]bool)
	for t.Kind == TypeClass && (levels == 0 || len(c.valueCalls[node]) < levels) {
		if levels == 0 && seen[t.Symbol] {
			c.report(DiagnosticDefaultMember, node, "Default-member evaluation is circular")
			return c.intrinsic[TypeError]
		}
		seen[t.Symbol] = true
		sig, member := c.defaultSignature(node, t, ast.KindGetAccessor)
		if sig == nil {
			return c.intrinsic[TypeError]
		}
		r := c.implicitCall(node, sig, member)
		c.valueCalls[node] = append(c.valueCalls[node], r)
		t = r.ResultType
	}
	return t
}

// implicitCall calls a getter on the value of node. The call may coexist with an
// explicit one on this syntax, so it stays in a separate operation record.
func (c *Checker) implicitCall(node *ast.Node, sig *Signature, member *ast.Symbol) *CallResolution {
	old, oldSignature := c.calls[node], c.resolved[node]
	delete(c.calls, node)
	r := c.invocation(node, node, node, sig, nil, nil, member)
	c.calls[node], c.resolved[node] = old, oldSignature
	if old == nil {
		delete(c.calls, node)
	}
	if oldSignature == nil {
		delete(c.resolved, node)
	}
	return r
}
