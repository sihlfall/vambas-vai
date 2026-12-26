package lowering

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

// Providers form a persistent outer-to-inner ownership path. A projection
// shares its base's link; only dynamic indexing adds a node. No instruction
// search or path copying is needed when constructing a derived reference.
type referenceProvider struct {
	outer      *referenceProvider
	ref, token ir.ValueID
	start, end int
}

func (b *procedureBuilder) trackReferenceProvider(in ir.Instruction) {
	if b.referenceProviders == nil {
		b.referenceProviders = make(map[ir.ValueID]*referenceProvider)
		b.referenceFixed = make(map[ir.ValueID]bool)
		b.referencePlans = make(map[*ir.Statement][]*referenceProvider)
	}
	at := len(b.statement.Instructions) - 1
	var receiver ir.Type
	if len(in.Args) > 0 {
		receiver = b.types[in.Args[0]]
	}
	if array, ok := ir.DescribeArrayReference(b.program, b.procedure, in, receiver); ok {
		b.referenceFixed[in.ID] = len(array.Bounds) != 0
	}
	for _, arg := range in.Args {
		if owner := b.referenceProviders[arg]; owner != nil {
			owner.end = at
		}
	}
	// OpCallBorrowReference deliberately ends provider provenance at capture.
	// Its outgoing header must not acquire a guard across later arguments.
	switch in.Op {
	case ir.OpVarPtr:
		b.referenceProviders[in.ID] = b.referenceProviders[in.Args[0]]
	case ir.OpConvert, ir.OpAdd, ir.OpSubtract:
		if t := ir.SuccessType(in.Type); t.Scalar == ir.LongPtr || t.Scalar == ir.LongLong {
			for _, arg := range in.Args {
				if p := b.referenceProviders[arg]; p != nil {
					b.referenceProviders[in.ID] = p
					break
				}
			}
		}
	case ir.OpFieldRef, ir.OpVariantRef, ir.OpBorrowVariantHeader, ir.OpCallVariantSlotRef, ir.OpVTableVariantOut:
		b.referenceProviders[in.ID] = b.referenceProviders[in.Args[0]]
	case ir.OpTry:
		if at == 0 {
			return
		}
		previous := b.statement.Instructions[at-1]
		if len(in.Args) == 1 {
			b.referenceProviders[in.ID] = b.referenceProviders[in.Args[0]]
		}
		if previous.Op == ir.OpArrayRefAcquire {
			if owner := b.referenceProviders[previous.Args[0]]; owner != nil {
				owner.token = in.ID
			}
		}
		if previous.Op == ir.OpArrayLocateRef {
			outer := b.referenceProviders[previous.Args[0]]
			if previous.Integer != 0 {
				b.referenceProviders[in.ID] = outer
			} else {
				owner := &referenceProvider{outer: outer, ref: in.ID, start: at, end: at}
				b.referenceProviders[in.ID] = owner
				b.referencePlans[b.statement] = append(b.referencePlans[b.statement], owner)
			}
		}
	}
}

// Explicit foreign/scope captures share exactly the same provider chain. The
// tokens are exposed early because ABI conversion can release and later rebuild
// a destination, or move its protection into a persistent With/For scope.
func (b *procedureBuilder) protectReference(n *ast.Node, ref ir.ValueID) {
	var path []*referenceProvider
	for p := b.referenceProviders[ref]; p != nil; p = p.outer {
		path = append(path, p)
	}
	for i := len(path) - 1; i >= 0; i-- {
		p := path[i]
		if p.token == 0 {
			t := b.types[p.ref]
			t.Form = ir.Value
			p.token = b.operation(n, ir.OpArrayRefAcquire, ir.ElementOf(t), ir.MayRaise|ir.ManagesLifetime, p.ref)
		}
	}
	if len(path) != 0 {
		if b.referenceTokens == nil {
			b.referenceTokens = make(map[ir.ValueID][]ir.ValueID)
		}
		tokens := append([]ir.ValueID(nil), b.referenceTokens[ref]...)
		present := make(map[ir.ValueID]bool, len(tokens)+len(path))
		for _, token := range tokens {
			present[token] = true
		}
		for i := len(path) - 1; i >= 0; i-- {
			if !present[path[i].token] {
				tokens = append(tokens, path[i].token)
				present[path[i].token] = true
			}
		}
		b.referenceTokens[ref] = tokens
		b.protectDeclareDestination(ref)
	}
}

// Resolve lifetimes with bounded passes over each region. Last uses were
// recorded while emitting; propagate them through links once, then place each
// promotion at its first barrier and its drop after its last use. Construction
// remains borrow-first: no acquire/drop pair is emitted for a short borrow.
func (b *procedureBuilder) finishReferenceLifetimes() {
	for _, s := range b.procedure.Statements {
		providers := b.referencePlans[s]
		if len(providers) == 0 {
			continue
		}
		for _, p := range providers {
			p.start, p.end = -1, -1
		}
		for i, in := range s.Instructions {
			if p := b.referenceProviders[in.ID]; p != nil && p.ref == in.ID {
				p.start, p.end = i, max(i, p.end)
			}
			for _, arg := range in.Args {
				if p := b.referenceProviders[arg]; p != nil {
					p.end = i
				}
			}
		}
		for i := len(providers) - 1; i >= 0; i-- {
			p := providers[i]
			if p.outer != nil {
				p.outer.end = max(p.outer.end, p.end)
			}
		}
		next := make([]int, len(s.Instructions)+1)
		next[len(s.Instructions)] = len(s.Instructions)
		for i := len(s.Instructions) - 1; i >= 0; i-- {
			in := s.Instructions[i]
			args := make([]ir.Type, len(in.Args))
			for j, arg := range in.Args {
				args[j] = b.types[arg]
			}
			next[i] = next[i+1]
			if ir.ReferenceBarrier(b.program, in, args) {
				next[i] = i
			}
		}
		acquire := make(map[int][]*referenceProvider)
		drop := make(map[int][]*referenceProvider)
		// Explicit captures can be emitted after a whole reference is resolved.
		// Move their existing pair earlier if a partial path already crossed a
		// barrier. Keep its SSA identities for ABI paths and scope transfers.
		tokenAt := make(map[ir.ValueID]int)
		for i, in := range s.Instructions {
			if in.Op == ir.OpTry && i > 0 && s.Instructions[i-1].Op == ir.OpArrayRefAcquire {
				tokenAt[in.ID] = i - 1
			}
		}
		moved := make(map[ir.ValueID][2]ir.Instruction)
		skip := make(map[ir.ValueID]bool)
		for _, p := range providers {
			if p.start < 0 {
				continue
			}
			at := next[p.start+1]
			if at > p.end {
				continue
			}
			if p.token != 0 {
				if from, ok := tokenAt[p.token]; ok && at < from {
					pair := [2]ir.Instruction{s.Instructions[from], s.Instructions[from+1]}
					moved[p.token] = pair
					skip[pair[0].ID], skip[pair[1].ID] = true, true
					acquire[at] = append(acquire[at], p)
				}
				continue // Explicit ABI/scope token already has its own drop/transfer.
			}
			acquire[at] = append(acquire[at], p)
			end := p.end
			if s.Instructions[end].Type.IsResult() {
				end++ // Keep the Result/Try pair adjacent, including failure cleanup.
			}
			drop[end] = append(drop[end], p)
		}
		original := s.Instructions
		s.Instructions, s.Cleanup = nil, nil
		appendInstruction := func(in ir.Instruction) {
			s.Instructions = append(s.Instructions, in)
			if in.Ownership == ir.Owned {
				s.Cleanup = append(s.Cleanup, in.ID)
			}
		}
		for i, in := range original {
			for _, p := range acquire[i] {
				if pair, ok := moved[p.token]; ok {
					appendInstruction(pair[0])
					appendInstruction(pair[1])
					continue
				}
				t := b.types[p.ref]
				t.Form = ir.Value
				t = ir.ElementOf(t)
				b.nextValue++
				result := b.nextValue
				appendInstruction(ir.Instruction{ID: result, Op: ir.OpArrayRefAcquire, Type: ir.ResultOf(t), Args: []ir.ValueID{p.ref}, Effects: ir.MayRaise | ir.ManagesLifetime, Source: in.Source})
				b.nextValue++
				p.token = b.nextValue
				appendInstruction(ir.Instruction{ID: p.token, Op: ir.OpTry, Type: t, Args: []ir.ValueID{result}, Effects: ir.ManagesLifetime, Ownership: ir.Owned, OnError: ir.Propagate, Source: in.Source})
			}
			if !skip[in.ID] {
				appendInstruction(in)
			}
			for j := len(drop[i]) - 1; j >= 0; j-- {
				b.nextValue++
				appendInstruction(ir.Instruction{ID: b.nextValue, Op: ir.OpReleaseElement, Type: ir.Type{Scalar: ir.Void}, Args: []ir.ValueID{drop[i][j].token}, Effects: ir.ManagesLifetime, Source: in.Source})
			}
		}
	}
}
