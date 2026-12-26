package ir

// Verification reconstructs provenance independently of lowering's cached links.
// Inline projections share a link; dynamic indexing adds one. Each provider
// must be protected for the part of its live range spanning reentry/replacement.
func verifyArrayBorrows(program *Program, procedure *Procedure, s *Statement, report func(Source, string, ...any)) {
	type provider struct {
		outer             *provider
		ref               ValueID
		start, end, holds int
		invalid           bool
	}
	refs := make(map[ValueID]*provider)
	types := make(map[ValueID]Type)
	direct := make(map[ValueID]bool)
	fixed := make(map[ValueID]bool)
	guards := make(map[ValueID]*provider)
	var providers []*provider
	for i, in := range s.Instructions {
		var receiver Type
		if len(in.Args) > 0 {
			receiver = types[in.Args[0]]
		}
		if array, ok := DescribeArrayReference(program, procedure, in, receiver); ok {
			fixed[in.ID] = len(array.Bounds) != 0
		}
		types[in.ID] = in.Type
		for _, arg := range in.Args {
			if p := refs[arg]; p != nil {
				p.end = i
			}
		}
		// OpCallBorrowReference deliberately ends provider provenance at capture.
		// Its outgoing header must not acquire a guard across later arguments.
		switch in.Op {
		case OpVarPtr:
			if len(in.Args) > 0 {
				refs[in.ID] = refs[in.Args[0]]
			}
		case OpConvert, OpAdd, OpSubtract:
			if t := SuccessType(in.Type); t.Scalar == LongPtr || t.Scalar == LongLong {
				for _, arg := range in.Args {
					if p := refs[arg]; p != nil {
						refs[in.ID] = p
						break
					}
				}
			}
		case OpArrayLocateRef, OpArrayFlatRef:
			if len(in.Args) == 0 {
				continue
			}
			p := refs[in.Args[0]]
			if in.Integer == 1 && !fixed[in.Args[0]] {
				report(in.Source, "fixed locate_ref requires declared fixed storage")
			}
			if !fixed[in.Args[0]] {
				p = &provider{outer: p, ref: in.ID, start: i, end: i}
				providers = append(providers, p)
			}
			if in.Integer != 0 && in.Integer != 1 {
				report(in.Source, "invalid fixed-array reference flag")
			}
			refs[in.ID] = p
		case OpFieldRef, OpVariantRef, OpCallVariantSlotRef:
			if len(in.Args) > 0 {
				refs[in.ID] = refs[in.Args[0]]
			}
		case OpTry:
			if len(in.Args) == 0 || i == 0 {
				continue
			}
			previous := s.Instructions[i-1]
			refs[in.ID] = refs[in.Args[0]]
			if in.Type.Form == Reference {
				refs[in.ID] = refs[in.Args[0]]
				direct[in.ID] = previous.Op == OpArrayLocateRef && len(previous.Args) != 0 && !fixed[previous.Args[0]]
			}
			if previous.Op == OpArrayRefAcquire && len(previous.Args) > 0 {
				guards[in.ID] = refs[previous.Args[0]]
			}
		case OpArrayRefAcquire:
			if len(in.Args) != 1 || !direct[in.Args[0]] || refs[in.Args[0]] == nil {
				report(in.Source, "array_ref_acquire requires a direct dynamic locate_ref result")
			}
		}
	}
	for i := len(providers) - 1; i >= 0; i-- {
		p := providers[i]
		if p.outer != nil {
			p.outer.end = max(p.outer.end, p.end)
		}
	}
	starts, ends := make(map[int][]*provider), make(map[int][]*provider)
	for _, p := range providers {
		starts[p.start] = append(starts[p.start], p)
		ends[p.end] = append(ends[p.end], p)
	}
	unprotected := make(map[*provider]bool)
	for i, in := range s.Instructions {
		for _, p := range starts[i] {
			unprotected[p] = true
		}
		for _, arg := range in.Args {
			for p := refs[arg]; p != nil; p = p.outer {
				if p.invalid {
					report(in.Source, "%s: borrowed array reference used after storage invalidation", in.Op)
					break
				}
			}
		}
		if p := guards[in.ID]; p != nil {
			p.holds++
			delete(unprotected, p)
		}
		if in.Op == OpReleaseElement && len(in.Args) == 1 {
			if p := guards[in.Args[0]]; p != nil {
				p.holds--
				if p.holds == 0 && p.end > i {
					unprotected[p] = true
				}
			}
		}
		args := make([]Type, len(in.Args))
		for j, arg := range in.Args {
			args[j] = types[arg]
		}
		if ReferenceBarrier(program, in, args) {
			for p := range unprotected {
				if p.start < i && !p.invalid {
					message := "%s: borrowed array reference spans storage replacement or user-code execution"
					if in.Op == OpVarPtr || in.Op == OpObjPtr {
						message = "%s: borrowed array reference cannot escape"
					}
					report(in.Source, message, in.Op)
					p.invalid = true
					delete(unprotected, p)
				}
			}
		}
		for _, p := range ends[i] {
			delete(unprotected, p)
		}
	}
}
