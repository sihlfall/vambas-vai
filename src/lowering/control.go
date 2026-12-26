package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
)

type controlEdge struct {
	from, to *ir.Statement
	field    int // 0: recovery Next, 1: Target, 2: FalseTarget, 3+i: Cases[i].Target.
}

func (b *procedureBuilder) block(n *ast.Node) *ir.Statement {
	return &ir.Statement{Source: source(n), Scope: b.scope}
}
func (b *procedureBuilder) activate(s *ir.Statement) {
	if b.statement != nil && b.statement.End == ir.Continue && !b.nextSet[b.statement] {
		b.link(b.statement, s, 0)
	}
	s.ID = ir.StatementID(len(b.procedure.Statements) + 1)
	s.Retry = s.ID
	s.Scope = b.scope
	b.procedure.Statements = append(b.procedure.Statements, s)
	b.statement = s
}
func (b *procedureBuilder) link(from, to *ir.Statement, field int) {
	b.edges = append(b.edges, controlEdge{from, to, field})
	if field == 0 {
		b.nextSet[from] = true
	}
}
func (b *procedureBuilder) jump(to *ir.Statement) {
	b.statement.End = ir.Jump
	b.link(b.statement, to, 1)
}
func (b *procedureBuilder) fallthroughTo(to *ir.Statement) {
	if b.statement.End == ir.Continue {
		// Resume Next follows this branch's continuation too; the next emitted
		// region may belong to a different Case/Else body.
		if !b.nextSet[b.statement] {
			b.link(b.statement, to, 0)
		}
		b.jump(to)
	}
}
func (b *procedureBuilder) branch(value ir.ValueID, yes, no *ir.Statement) {
	b.statement.End = ir.Branch
	b.statement.Condition = value
	b.link(b.statement, yes, 1)
	b.link(b.statement, no, 2)
}
func (b *procedureBuilder) resolveEdges() {
	for i, s := range b.procedure.Statements {
		if s.End != ir.Return && s.End != ir.Halt && !b.nextSet[s] && i+1 < len(b.procedure.Statements) {
			s.Next = b.procedure.Statements[i+1].ID
		}
	}
	for _, edge := range b.edges {
		switch edge.field {
		case -1:
			edge.from.Handler = edge.to.ID
		case 0:
			edge.from.Next = edge.to.ID
		case 1:
			edge.from.Target = edge.to.ID
		case 2:
			edge.from.FalseTarget = edge.to.ID
		default:
			edge.from.Cases[edge.field-3].Target = edge.to.ID
		}
		if edge.from.Source.Node.Kind == ast.KindGotoStatement || edge.from.Source.Node.Kind == ast.KindOnGotoStatement || edge.from.End == ir.Gosub && edge.field == 1 {
			scope := edge.from.Scope
			for scope != 0 && scope != edge.to.Scope {
				scope = b.procedure.Scopes[scope-1].Parent
			}
			if scope != edge.to.Scope {
				name := "GoTo"
				if edge.from.End == ir.Gosub {
					name = "GoSub"
				}
				b.unsupported(edge.from.Source.Node, name+" entering an uninitialized resource scope")
			}
		}
	}
}
func (b *procedureBuilder) sequence(n *ast.Node) {
	if n == nil {
		return
	}
	if n.Kind != ast.KindBlock {
		b.lowerStatement(n)
		return
	}
	for _, statement := range nodes(n.AsBlock().Statements) {
		b.lowerStatement(statement)
	}
}
func (b *procedureBuilder) condition(n *ast.Node) ir.ValueID {
	return b.conditionValue(n, b.expression(n))
}
func (b *procedureBuilder) conditionValue(n *ast.Node, value ir.ValueID) ir.ValueID {
	t := b.types[value]
	if t.Scalar == ir.Boolean {
		return value
	}
	if t.Scalar == ir.Date || t.Scalar == ir.Currency {
		return b.coerce(n, value, ir.Type{Scalar: ir.Boolean})
	}
	if t.Scalar == ir.String || ir.IsObject(t) {
		value = b.coerce(n, value, ir.Type{Scalar: ir.Variant})
		t = b.types[value]
	}
	effects := ir.Effects(0)
	if t.Scalar == ir.Variant {
		effects = ir.MayRaise
	}
	if t.Scalar != ir.Byte && t.Scalar != ir.Integer && t.Scalar != ir.Long && t.Scalar != ir.Variant && !ir.Wide(t) && !ir.Floating(t) {
		b.unsupported(n, "condition type "+t.String())
		return 0
	}
	return b.operation(n, ir.OpCondition, ir.Type{Scalar: ir.Boolean}, effects, value)
}
func (b *procedureBuilder) ifStatement(node *ast.Node) {
	n := node.AsIfStatement()
	header := b.statement
	yes, done := b.block(n.ThenStatement), b.block(node)
	no := done
	if n.ElseStatement != nil {
		no = b.block(n.ElseStatement)
	}
	b.branch(b.condition(n.Expression), yes, no)
	b.link(header, done, 0)
	b.activate(yes)
	b.sequence(n.ThenStatement)
	b.fallthroughTo(done)
	if n.ElseStatement != nil {
		b.activate(no)
		b.sequence(n.ElseStatement)
	}
	b.activate(done)
}
func (b *procedureBuilder) whileStatement(node *ast.Node) {
	n := node.AsWhileStatement()
	header := b.statement
	body, done := b.block(n.Statement), b.block(node)
	b.branch(b.condition(n.Expression), body, done)
	b.link(header, done, 0)
	b.activate(body)
	b.sequence(n.Statement)
	b.fallthroughTo(header)
	b.activate(done)
}
func (b *procedureBuilder) doStatement(node *ast.Node) {
	n := node.AsDoStatement()
	header := b.statement
	body, done := b.block(n.Statement), b.block(node)
	b.exits[node] = done
	if n.Expression != nil && !n.ConditionAtEnd {
		value := b.condition(n.Expression)
		if n.ConditionKind == ast.KindUNTIL {
			b.branch(value, done, body)
		} else {
			b.branch(value, body, done)
		}
	} else {
		b.jump(body)
	}
	b.link(header, done, 0)
	b.activate(body)
	b.sequence(n.Statement)
	if n.ConditionAtEnd {
		b.newStatement(node)
		value := b.condition(n.Expression)
		if n.ConditionKind == ast.KindUNTIL {
			b.branch(value, done, body)
		} else {
			b.branch(value, body, done)
		}
	} else {
		b.fallthroughTo(header)
	}
	b.activate(done)
}
func (b *procedureBuilder) load(n *ast.Node, slot ir.SlotID) ir.ValueID {
	t := b.procedure.Slots[slot-1].Type
	if ir.Managed(t) {
		return b.managedStorage(n, ir.OpLoadManaged, t, slot)
	}
	return b.emit(ir.Instruction{Op: ir.OpLoad, Type: t, Slot: slot, Source: source(n)})
}
func (b *procedureBuilder) forStatement(node *ast.Node) {
	n := node.AsForStatement()
	initial := n.Initializer.AsLetStatement()
	header := b.statement
	s := b.checker.GetStorageAtLocation(initial.LExpression)
	if s.Kind != checker.StorageVariable && s.Kind != checker.StorageArrayElement {
		b.unsupported(node, "For counter storage/type")
		return
	}
	switch s.Type.Kind {
	case checker.TypeByte, checker.TypeInteger, checker.TypeLong, checker.TypeLongLong, checker.TypeLongPtr,
		checker.TypeSingle, checker.TypeDouble, checker.TypeCurrency, checker.TypeDate, checker.TypeVariant:
	default:
		b.unsupported(node, "For counter storage/type")
		return
	}
	field := b.isRecordField(s) || b.isClassField(s)
	stable := b.isClassField(s) && (s.Receiver == nil || s.Receiver.Kind == ast.KindMeExpression) || b.isRecordField(s) && b.stableRecordStorage(s.Receiver)
	// The indices in For a(i) = … are evaluated again for each write to the
	// counter, but not for the test, which uses the value just written:
	// llvm/audits/object-values/2026-12-24-vb6-wine-assignment-targets.
	located := s.Kind == checker.StorageArrayElement || field && !stable
	counterType := b.scalar(initial.LExpression, s.Type, false)
	counter := ir.SlotID(0)
	if located {
		counter = b.addSlot(node, nil, "$for.counter", counterType, ir.LoopState, false)
	} else if !field {
		counter = b.storage(initial.LExpression, s)
	}
	if counter == 0 && !field {
		return
	}
	loadCounter := func() ir.ValueID {
		if located {
			return b.load(node, counter)
		}
		if field {
			return b.readReference(node, b.reference(initial.LExpression, s))
		}
		return b.load(node, counter)
	}
	var element ir.ValueID
	storeCounter := func(value ir.ValueID) {
		if located {
			b.store(node, counter, value)
			b.writeReference(node, element, b.load(node, counter))
		} else if field {
			b.writeReference(node, b.reference(initial.LExpression, s), value)
		} else {
			b.store(node, counter, value)
		}
	}
	start, limit, step := b.forBounds(n, counterType, func() {
		if located {
			element = b.reference(initial.LExpression, s)
		}
	})
	if start == 0 || limit == 0 || step == 0 {
		return
	}
	common := counterType
	if common.Scalar == ir.Variant {
		// VB6 assigns the start value before it converts limit and step.
		values := []ir.ValueID{start, limit, step}
		convert := func(value ir.ValueID) ir.ValueID {
			return b.operation(node, ir.OpForValue, common, ir.MayRaise|ir.ManagesLifetime, append([]ir.ValueID{value}, values...)...)
		}
		storeCounter(convert(start))
		limit, step = convert(limit), convert(step)
	}
	endSlot := b.addSlot(node, nil, "$for.limit", counterType, ir.LoopState, false)
	b.store(node, endSlot, limit)
	// After a failed For statement, Next adds 1 to an Integer or Long counter
	// without Step, and otherwise the initial value 0 of this slot.
	stepSlot := ir.SlotID(0)
	if n.Step != nil || !forIncrement(counterType) {
		stepSlot = b.addSlot(node, nil, "$for.step", counterType, ir.LoopState, false)
		b.store(node, stepSlot, step)
	}
	loadStep := func() ir.ValueID {
		if stepSlot == 0 {
			return b.literal(node, counterType, 1)
		}
		return b.load(node, stepSlot)
	}
	flag := ir.SlotID(0)
	if common.Scalar == ir.Variant {
		flag = b.addSlot(node, nil, "$for.initialized", ir.Type{Scalar: ir.Boolean}, ir.LoopState, false)
		b.store(node, flag, b.literal(node, ir.Type{Scalar: ir.Boolean}, -1))
	} else {
		storeCounter(start)
	}
	switch common.Scalar {
	case ir.Byte:
		common.Scalar = ir.Integer
	case ir.Date:
		common.Scalar = ir.Double
	}
	test, body, next, done := b.block(node), b.block(n.Statement), b.block(node), b.block(node)
	b.exits[node] = done
	b.jump(test)
	// Resume Next after a failed For statement enters the body.
	b.link(header, body, 0)
	b.activate(test)
	current := b.coerce(node, loadCounter(), common)
	end := b.coerce(node, b.load(node, endSlot), common)
	increment := b.coerce(node, loadStep(), common)
	var condition ir.ValueID
	if common.Scalar == ir.Variant {
		condition = b.operation(node, ir.OpForTest, ir.Type{Scalar: ir.Boolean}, ir.MayRaise, current, end, increment)
	} else {
		zero := b.numericLiteral(node, common, 0)
		boolean := ir.Type{Scalar: ir.Boolean}
		positive := b.compare(node, ir.OpGreaterEqual, increment, zero)
		negative := b.compare(node, ir.OpLess, increment, zero)
		under := b.compare(node, ir.OpLessEqual, current, end)
		over := b.compare(node, ir.OpGreaterEqual, current, end)
		a := b.operation(node, ir.OpAnd, boolean, 0, positive, under)
		c := b.operation(node, ir.OpAnd, boolean, 0, negative, over)
		condition = b.operation(node, ir.OpOr, boolean, 0, a, c)
	}
	b.branch(condition, body, done)
	b.link(test, done, 0)
	b.activate(body)
	b.sequence(n.Statement)
	b.fallthroughTo(next)
	b.activate(next)
	if located {
		element = b.reference(initial.LExpression, s)
	}
	if flag != 0 {
		b.operation(node, ir.OpCheckInitialized, ir.Type{Scalar: ir.Void}, ir.MayRaise, b.load(node, flag))
	}
	if located {
		current = b.snapshotReference(node, element)
	} else {
		current = loadCounter()
	}
	current = b.coerce(node, current, common)
	increment = b.coerce(node, loadStep(), common)
	effects := ir.MayRaise
	if common.Scalar == ir.Variant {
		effects |= ir.ManagesLifetime
	}
	value := b.floatingOperation(node, ir.OpAdd, common, effects, current, increment)
	storeCounter(b.coerce(node, value, counterType))
	b.jump(test)
	b.link(next, done, 0)
	b.activate(done)
}

// forIncrement reports whether Next has a form that adds 1 to a counter of
// type t without reading a stored step.
func forIncrement(t ir.Type) bool {
	return t.Scalar == ir.Integer || t.Scalar == ir.Long || t.Scalar == ir.LongLong || t.Scalar == ir.LongPtr
}

// forBounds evaluates start, limit and step in this order, with locate after
// start. A typed counter converts each value at once. For a Variant counter,
// the default values of objects follow after the three expressions.
func (b *procedureBuilder) forBounds(n *ast.ForStatement, counter ir.Type, locate func()) (start, limit, step ir.ValueID) {
	variant := ir.Type{Scalar: ir.Variant}
	evaluate := func(e *ast.Node) ir.ValueID {
		if counter == variant {
			return b.coerce(e, b.expression(e), variant)
		}
		if kind := b.checker.GetTypeAtLocation(e).Kind; kind == checker.TypeVariant || kind == checker.TypeObject || kind == checker.TypeClass {
			return b.coerce(e, b.valueOperand(e), counter)
		}
		return b.coerce(e, b.expression(e), counter)
	}
	start = evaluate(n.Initializer.AsLetStatement().RExpression)
	locate()
	limit = evaluate(n.Limit)
	if n.Step != nil {
		step = evaluate(n.Step)
	} else {
		one := b.literal(n.Initializer, ir.Type{Scalar: ir.Byte}, 1)
		step = b.coerce(n.Initializer, one, counter)
	}
	if counter == variant {
		for i, e := range []*ast.Node{n.Initializer.AsLetStatement().RExpression, n.Limit, n.Step} {
			if e == nil {
				continue
			}
			if kind := b.checker.GetTypeAtLocation(e).Kind; kind != checker.TypeVariant && kind != checker.TypeObject && kind != checker.TypeClass {
				continue
			}
			value := []*ir.ValueID{&start, &limit, &step}[i]
			*value = b.objectValue(e, *value, 0)
		}
	}
	return start, limit, step
}
