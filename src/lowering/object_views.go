package lowering

import "sihlfall.ch/vambas-vai/ir"

// A storage location stays selected if all of its writers preserve a selected
// view and no alias can expose it to a raw write.
type objectStorage struct {
	promote bool
	needs   []*objectStorage
}

type objectViewPass struct {
	program *ir.Program
	storage map[*ir.Type]*objectStorage
}

func sealNativeClasses(program *ir.Program) {
	for i := range program.Classes {
		c := &program.Classes[i]
		c.Sealed = c.COM == nil && c.COMEvents == nil
	}
	for _, c := range program.Classes {
		for _, iface := range c.Interfaces {
			program.Classes[iface.Class-1].Sealed = false
		}
	}
}

func (l *lowerer) selectObjectStorage() {
	program := l.program
	pass := objectViewPass{program: program, storage: make(map[*ir.Type]*objectStorage)}
	add := func(t *ir.Type) {
		if t.Scalar == ir.ObjectDeclaredAs {
			pass.storage[t] = &objectStorage{promote: true}
		}
	}
	for i := range program.Globals {
		add(&program.Globals[i].Type)
	}
	for i := range program.Classes {
		class := &program.Classes[i]
		for j := range class.Fields {
			field := &class.Fields[j]
			add(&field.Type)
		}
		if ir.EventPassesSelectedViews(*class) {
			for j := range class.Events {
				for k := range class.Events[j].Parameters {
					add(&class.Events[j].Parameters[k].Type)
				}
			}
		}
	}
	rawEntries := ir.RawObjectParameterEntries(program)
	for _, p := range program.Procedures {
		if p.COMMember != nil || p.COMPublic != nil || p.COMReceiver != nil || !p.Sender.IsZero() {
			continue
		}
		for i := range p.Slots {
			s := &p.Slots[i]
			if s.Kind != ir.GlobalAlias && (s.Kind != ir.Parameter || !rawEntries[p.ID]) {
				add(&s.Type)
			}
		}
	}
	pass.connectSignatures()
	for _, p := range program.Procedures {
		if p.COMPublic != nil || p.COMReceiver != nil {
			continue
		}
		for _, s := range p.Statements {
			pass.analyze(p, s)
		}
	}

	for changed := true; changed; {
		changed = false
		for _, storage := range pass.storage {
			if !storage.promote {
				continue
			}
			for _, source := range storage.needs {
				if !source.promote {
					storage.promote = false
					changed = true
					break
				}
			}
		}
	}
	for t, storage := range pass.storage {
		if storage.promote {
			*t = ir.ViewOf(t.Class)
		}
	}
	for _, p := range program.Procedures {
		for i := range p.Slots {
			slot := &p.Slots[i]
			if slot.Global != 0 {
				slot.Type = *pass.slot(p, slot.ID)
			}
		}
		if p.ResultSlot != 0 && p.ReturnType.Scalar == ir.ObjectDeclaredAs {
			p.ReturnType = p.Slots[p.ResultSlot-1].Type
		}
		if p.Invocation != nil {
			for i := range p.Invocation.Parameters {
				p.Invocation.Parameters[i].Type = p.Slots[p.Parameters[i+1]-1].Type
			}
		}
	}
	for _, p := range program.Procedures {
		if p.COMPublic != nil {
			member := program.Procedures[p.COMPublic.Member-1]
			rebuild := member.ReturnType.Scalar == ir.ObjectViewOf
			for i := range p.COMPublic.Parameters {
				t := member.Slots[member.Parameters[i+1]-1].Type
				if t.Scalar == ir.ObjectViewOf {
					p.COMPublic.Parameters[i].Type = t
					rebuild = true
				}
			}
			if rebuild {
				l.buildCOMPublicEntry(p, member)
			}
		} else if p.COMReceiver == nil {
			for _, s := range p.Statements {
				pass.rewrite(p, s)
			}
		}
	}
}

func (pass *objectViewPass) slot(p *ir.Procedure, id ir.SlotID) *ir.Type {
	if id == 0 {
		return nil
	}
	s := &p.Slots[id-1]
	if s.Global != 0 {
		return &pass.program.Globals[s.Global-1].Type
	}
	return &s.Type
}

func (pass *objectViewPass) field(in ir.Instruction) *ir.Type {
	return &pass.program.Classes[in.Class-1].Fields[in.Field].Type
}

func (pass *objectViewPass) depend(target, source *ir.Type) {
	if a := pass.storage[target]; a != nil {
		if b := pass.storage[source]; b == nil {
			a.promote = false
		} else if a != b {
			a.needs = append(a.needs, b)
		}
	}
}

func (pass *objectViewPass) match(a, b *ir.Type) {
	pass.depend(a, b)
	pass.depend(b, a)
}

func (pass *objectViewPass) connectSignatures() {
	for _, c := range pass.program.Classes {
		for _, iface := range c.Interfaces {
			for _, m := range iface.Methods {
				a, b := pass.program.Procedures[m.Declaration-1], pass.program.Procedures[m.Implementation-1]
				pass.match(pass.slot(a, a.ResultSlot), pass.slot(b, b.ResultSlot))
				for i := 1; i < len(a.Parameters); i++ {
					pass.match(pass.slot(a, a.Parameters[i]), pass.slot(b, b.Parameters[i]))
				}
			}
		}
		for _, h := range c.EventHandlers {
			p, e := pass.program.Procedures[h.Procedure-1], pass.program.Event(h.Event)
			for i := range e.Parameters {
				pass.match(&e.Parameters[i].Type, pass.slot(p, p.Parameters[i+1]))
			}
		}
	}
	for _, p := range pass.program.Procedures {
		if p.Invocation == nil {
			continue
		}
		for i, formal := range p.Invocation.Parameters {
			if formal.Optional {
				pass.depend(pass.slot(p, p.Parameters[i+1]), nil)
			}
			if formal.Default != 0 {
				d := pass.program.Procedures[formal.Default-1]
				pass.depend(pass.slot(d, d.ResultSlot), nil)
			}
		}
	}
}

func (pass *objectViewPass) analyze(p *ir.Procedure, s *ir.Statement) {
	defs := make(map[ir.ValueID]ir.Instruction)
	origins := make(map[ir.ValueID]*ir.Type)
	scanStore := func(target *ir.Type, value ir.ValueID) {
		if target == nil || pass.storage[target] == nil {
			return
		}
		from := defs[value]
		want := ir.ViewOf(target.Class)
		if from.Op == ir.OpObjectNull || from.Type == want || ir.ObjectWidens(from.Type, want) {
			return
		}
		pass.depend(target, origins[value])
	}
	for _, in := range s.Instructions {
		switch in.Op {
		case ir.OpLoad, ir.OpLoadManaged, ir.OpAddress:
			origins[in.ID] = pass.slot(p, in.Slot)
		case ir.OpClassFieldRef:
			origins[in.ID] = pass.field(in)
		case ir.OpReadReference, ir.OpObjectAutoLoad, ir.OpTry:
			origins[in.ID] = origins[in.Args[0]]
		case ir.OpStore, ir.OpStoreManaged:
			scanStore(pass.slot(p, in.Slot), in.Args[0])
		case ir.OpWriteReference, ir.OpObjectExchange:
			scanStore(origins[in.Args[0]], in.Args[1])
		case ir.OpEventStore:
			scanStore(pass.field(in), in.Args[1])
		case ir.OpCall, ir.OpInterfaceCall:
			callee := pass.program.Procedures[in.Callee-1]
			origins[in.ID] = pass.slot(callee, callee.ResultSlot)
			for i, id := range callee.Parameters {
				if callee.Slots[id-1].ByRef {
					pass.match(pass.slot(callee, id), origins[in.Args[i]])
				} else {
					scanStore(pass.slot(callee, id), in.Args[i])
				}
			}
		case ir.OpRaiseEvent:
			event := pass.program.Event(in.Event)
			for i, formal := range event.Parameters {
				if formal.ByRef {
					pass.match(&event.Parameters[i].Type, origins[in.Args[i]])
				} else {
					scanStore(&event.Parameters[i].Type, in.Args[i])
				}
			}
		case ir.OpAddressOf:
			target := pass.program.Procedures[in.Callee-1]
			for _, id := range target.Parameters {
				pass.depend(pass.slot(target, id), nil)
			}
		}
		for _, arg := range in.Args {
			if defs[arg].Type.Form != ir.Reference {
				continue
			}
			switch in.Op {
			case ir.OpReadReference, ir.OpWriteReference, ir.OpObjectExchange, ir.OpObjectAutoLoad,
				ir.OpEachObjectNext, ir.OpCall, ir.OpInterfaceCall, ir.OpRaiseEvent:
				continue
			}
			pass.depend(origins[arg], nil)
		}
		defs[in.ID] = in
	}
}

func (pass *objectViewPass) rewrite(p *ir.Procedure, s *ir.Statement) {
	types := make(map[ir.ValueID]ir.Type)
	nulls := make(map[ir.ValueID]int)
	aliases := make(map[ir.ValueID]ir.ValueID)
	out := s.Instructions[:0]
	retagNothing := func(id ir.ValueID, t ir.Type) {
		if index, ok := nulls[id]; ok && t.Scalar == ir.ObjectViewOf {
			t.Form = ir.Value
			out[index].Type, types[id] = t, t
		}
	}
	for i := 0; i < len(s.Instructions); i++ {
		in := s.Instructions[i]
		for j, arg := range in.Args {
			if alias := aliases[arg]; alias != 0 {
				in.Args[j] = alias
			}
		}
		plain := ir.SuccessType(in.Type)
		var selected ir.Type
		switch in.Op {
		case ir.OpObjectNull:
			nulls[in.ID] = len(out)
		case ir.OpStore, ir.OpStoreManaged:
			retagNothing(in.Args[0], *pass.slot(p, in.Slot))
		case ir.OpWriteReference, ir.OpObjectExchange:
			retagNothing(in.Args[1], types[in.Args[0]])
		case ir.OpEventStore:
			retagNothing(in.Args[1], *pass.field(in))
		case ir.OpRaiseEvent:
			for j, formal := range pass.program.Event(in.Event).Parameters {
				if !formal.ByRef {
					retagNothing(in.Args[j], formal.Type)
				}
			}
		case ir.OpLoad, ir.OpLoadManaged, ir.OpAddress:
			selected = *pass.slot(p, in.Slot)
		case ir.OpClassFieldRef:
			selected = *pass.field(in)
		case ir.OpReadReference, ir.OpObjectAutoLoad:
			selected = types[in.Args[0]]
		case ir.OpTry:
			selected = ir.SuccessType(types[in.Args[0]])
		case ir.OpCall, ir.OpInterfaceCall:
			callee := pass.program.Procedures[in.Callee-1]
			for j, id := range callee.Parameters {
				if slot := callee.Slots[id-1]; !slot.ByRef {
					retagNothing(in.Args[j], slot.Type)
				}
			}
			selected = callee.ReturnType
		case ir.OpClassCheck:
			t := types[in.Args[0]]
			if t == ir.ViewOf(in.Class) && pass.program.Classes[in.Class-1].Sealed {
				in.Op = ir.OpRequireNonNothing
			}
		case ir.OpInterfaceCheck:
			arg := in.Args[0]
			want := ir.ViewOf(in.Class)
			if types[arg] == want || ir.ObjectWidens(types[arg], want) {
				i++
				aliases[s.Instructions[i].ID] = arg
				continue
			}
		case ir.OpClassCast, ir.OpClassCastMove:
			t := types[in.Args[0]]
			if in.Class != 0 && (t == plain || ir.ObjectWidens(t, plain)) {
				i++
				try := s.Instructions[i]
				try.Op = ir.OpObjectCopy
				if in.Op == ir.OpClassCastMove {
					try.Op = ir.OpObjectMove
				}
				try.Args, try.OnError, try.Effects = in.Args, ir.NoErrorContinuation, ir.ManagesLifetime
				in = try
			}
		}
		if plain.Scalar == ir.ObjectDeclaredAs && selected.Scalar == ir.ObjectViewOf && selected.Class == plain.Class {
			in.Type.Scalar = ir.ObjectViewOf
		}
		out = append(out, in)
		types[in.ID] = in.Type
	}
	s.Instructions = out
}
