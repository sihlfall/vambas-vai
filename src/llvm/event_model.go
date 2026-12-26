package llvm

import (
	"crypto/sha256"
	"sort"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Prepared once per Emit, before procedure emission needs store indices. Native
// descriptors, layout, thunks and optional COM metadata share these selections;
// the verified semantic IR remains immutable.
type preparedClassEvents struct {
	fields       []preparedEventField
	fieldIndices []int // Indexed by class field; -1 for ordinary fields.
	handlers     []preparedEventHandler
	com          *preparedCOMEvents
}

type preparedEventField struct {
	index    uint32
	source   ir.ClassID
	handlers []preparedEventHandler
}

type preparedEventHandler struct {
	event        ir.EventID
	procedure    ir.ProcedureID
	controlIndex *int16
	thunk        int // Original handler index, independent of lookup-table order.
}

type preparedCOMEvents struct {
	iid      [16]byte
	dispids  []int32
	dispatch []int // Signed DISPID order; indices into the class's sources.
}

func prepareClassEvents(program *ir.Program) []preparedClassEvents {
	classes := make([]preparedClassEvents, len(program.Classes))
	for i, c := range program.Classes {
		class := &classes[i]
		class.fieldIndices = make([]int, len(c.Fields))
		for j, field := range c.Fields {
			class.fieldIndices[j] = -1
			if field.WithEvents {
				class.fieldIndices[j] = len(class.fields)
				class.fields = append(class.fields, preparedEventField{index: uint32(j), source: field.Class})
			}
		}
		for j, h := range c.EventHandlers {
			handler := preparedEventHandler{event: h.Event, procedure: h.Procedure, controlIndex: h.ControlIndex, thunk: j}
			class.handlers = append(class.handlers, handler)
			field := &class.fields[class.fieldIndices[h.Field]]
			field.handlers = append(field.handlers, handler)
		}
		if c.COMEvents != nil {
			class.com = prepareCOMEvents(program.Name, c)
		}
	}
	return classes
}

func prepareCOMEvents(name string, class ir.ClassDefinition) *preparedCOMEvents {
	events := class.Events
	com := &preparedCOMEvents{iid: class.COMEvents.IID, dispids: make([]int32, len(events)), dispatch: make([]int, len(events))}
	if com.iid == ([16]byte{}) {
		digest := sha256.Sum256([]byte("vambas.outgoing-interface.v1\x00" + strings.ToLower(name) + "\x00" + class.Source.FileName + "\x00" + strings.ToLower(class.Name)))
		copy(com.iid[:], digest[:16])
		com.iid[7] = (com.iid[7] & 15) | 0x80
		com.iid[8] = (com.iid[8] & 63) | 0x80
	}
	used := make(map[int32]bool)
	for _, event := range events {
		if event.MemberID != nil {
			used[*event.MemberID] = true
		}
	}
	next := int32(1)
	for i, event := range events {
		if event.MemberID != nil {
			com.dispids[i] = *event.MemberID
		} else {
			for used[next] {
				next++
			}
			com.dispids[i] = next
			used[next] = true
			next++
		}
		com.dispatch[i] = i
	}
	sort.Slice(com.dispatch, func(i, j int) bool { return com.dispids[com.dispatch[i]] < com.dispids[com.dispatch[j]] })
	return com
}
