package ir

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/typelib"
)

// EventID identifies an event by its declaring class and one-based column.
type EventID struct {
	Class  ClassID
	Column uint32
}

func (id EventID) IsZero() bool { return id == (EventID{}) }

func (id EventID) String() string { return fmt.Sprintf("@c%d.e%d", id.Class, id.Column) }

func (p *Program) Event(id EventID) *EventDefinition {
	if id.Class == 0 || uint64(id.Class) > uint64(len(p.Classes)) {
		return nil
	}
	events := p.Classes[id.Class-1].Events
	if id.Column == 0 || uint64(id.Column) > uint64(len(events)) {
		return nil
	}
	return &events[id.Column-1]
}

// EventDefinition is an implicitly public member of its class. It is neither an
// ordinary procedure nor a field and may share its name with either of them.
type EventDefinition struct {
	MemberID   *int32 // Explicit outgoing DISPID; nil requests automatic numbering.
	Name       string
	Source     Source
	Parameters []EventParameter
}

type EventParameter struct {
	Name    string
	Type    Type // A prepared value type; ByRef selects a reference operand at dispatch.
	ByRef   bool
	Class   ClassID
	Builtin uint8
	Source  Source
}

// EventHandler connects one WithEvents field to a checked native member.
type EventHandler struct {
	Field        uint32
	Event        EventID
	Procedure    ProcedureID
	ControlIndex *int16 // A fresh ByRef Integer before the event's declared parameters.
}

// RaiseEventEffects accounts conservatively for arbitrary connected callbacks,
// including reentry and ByRef stores completed before a subsequent callback fails.
// OpRaiseEvent returns Result<Void>, immediately extracted by OpTry. Its implicit
// source object is the containing procedure's Receiver; only that class may raise
// its events. Callbacks run synchronously in connection order. New connections
// wait for the next raise; disconnected pending callbacks are skipped. The first
// unhandled handler error stops dispatch and preserves completed ByRef writes.
const RaiseEventEffects = MayRaise | WritesStorage | CallsExternal | ReadsAmbientErr | WritesAmbientErr | ManagesLifetime | ReadsFileState | WritesFileState | ReadsClock | ReadsRandomState | WritesRandomState | Synchronizes

// Object/Variant stores can release an observer and disconnect its fields.
// Advise/Unadvise and foreign Release may synchronously reenter project code.
// WithEvents arguments themselves use temporaries without copyback.
func EventConnectionEffects(program *Program) Effects {
	// Event-producing classes can also be supplied by a host COM import wrapper.
	for _, class := range program.Classes {
		if len(class.Events) != 0 {
			return RaiseEventEffects
		}
		for _, field := range class.Fields {
			if field.WithEvents {
				return RaiseEventEffects
			}
		}
	}
	return 0
}

// The native event entry can use the lowering signature. COM receivers bind
// their own cells, and handwritten native event delivery has an untyped ABI.
func EventPassesSelectedViews(class ClassDefinition) bool {
	return class.COMEvents == nil && class.NativePrefix == ""
}

func RawObjectParameterEntries(program *Program) map[ProcedureID]bool {
	raw := make(map[ProcedureID]bool)
	for _, proc := range program.Procedures {
		if proc != nil && (proc.COMReceiver != nil || proc.COMMember != nil ||
			proc.NativeSymbol != "" || !proc.Sender.IsZero()) {
			raw[proc.ID] = true
		}
	}
	for _, class := range program.Classes {
		for _, handler := range class.EventHandlers {
			id := handler.Event.Class
			if id != 0 && int(id) <= len(program.Classes) && !EventPassesSelectedViews(program.Classes[id-1]) {
				raw[handler.Procedure] = true
			}
		}
	}
	return raw
}

func verifyEvents(program *Program, checkSource func(Source), checkType func(Type) bool, report func(Source, string, ...any)) {
	senders := make(map[EventID]int)
	receivers := make(map[EventID]int)
	for _, p := range program.Procedures {
		if p != nil && p.COMReceiver != nil {
			receivers[p.COMReceiver.Event]++
		}
		if p != nil && !p.Sender.IsZero() {
			senders[p.Sender]++
		}
	}
	for _, class := range program.Classes {
		verifyClassEvents(program, class, senders, receivers, checkSource, checkType, report)
	}
	for _, record := range program.Records {
		for _, field := range record.Fields {
			if field.WithEvents {
				report(field.Source, "WithEvents is only valid on class fields")
			}
		}
	}
}

func verifyClassEvents(program *Program, class ClassDefinition, senders, receivers map[EventID]int, checkSource func(Source), checkType func(Type) bool, report func(Source, string, ...any)) {
	names := make(map[string]bool)
	ids := make(map[int32]bool)
	for i, event := range class.Events {
		checkSource(event.Source)
		if event.Name == "" || strings.Contains(event.Name, "_") || ast.IdentifierTypeHint(event.Name[len(event.Name)-1]) != ast.KindNONE {
			report(event.Source, "invalid event name")
		}
		key := ast.SymbolNameKey(event.Name)
		if names[key] {
			report(event.Source, "duplicate event name in class")
		}
		names[key] = true
		if event.MemberID != nil {
			if !typelib.EventDISPID(*event.MemberID) || ids[*event.MemberID] {
				report(event.Source, "invalid or duplicate event DISPID")
			}
			ids[*event.MemberID] = true
		}
		if abi := class.COMEvents; abi != nil {
			id := EventID{Class: class.ID, Column: uint32(i + 1)}
			if class.COM == nil && senders[id] != 1 {
				report(event.Source, "native COM event requires exactly one sender")
			}
			if receivers[id] != 1 {
				report(event.Source, "COM event requires exactly one receiver")
			}
			if abi.Version < 1 || abi.Version > 4 || len(event.Parameters) > 60 {
				report(event.Source, "unsupported COM event profile or arity")
			}
			for _, p := range event.Parameters {
				t := p.Type
				if Array(t) {
					if abi.Version < 3 || !p.ByRef {
						report(p.Source, "COM event arrays require version 3 and ByRef")
					}
					t = ElementType(t)
				}
				switch t.Scalar {
				case Boolean, Byte, Integer, Long, LongLong, LongPtr, Single, Double, Currency, Date, String, Variant:
				case Object, ObjectDeclaredAs, ObjectViewOf:
					if abi.Version < 2 || Array(p.Type) && (p.Type.Class != 0 || p.Type.Builtin != 0) {
						report(p.Source, "unsupported COM event object parameter")
					}
				default:
					report(p.Source, "unsupported COM event parameter representation")
				}
			}
		}
		parameters := make(map[string]bool)
		for _, param := range event.Parameters {
			checkSource(param.Source)
			key := ast.SymbolNameKey(param.Name)
			t := param.Type
			needsReference := Array(t) || t.Scalar == Record
			if key == "" || parameters[key] || !checkType(t) || t.Form != Value ||
				!(ScalarValue(t) || Wide(t) || needsReference || IsObject(t)) || needsReference && !param.ByRef {
				report(param.Source, "invalid event parameter")
			}
			parameters[key] = true
			if param.Type.Scalar == ObjectViewOf && !EventPassesSelectedViews(class) {
				report(param.Source, "event entry requires declared object storage")
			}
			if int(param.Class) > len(program.Classes) || param.Builtin > 4 || param.Class != 0 && param.Builtin != 0 || (param.Class != 0 || param.Builtin != 0) && !IsObject(param.Type) {
				report(param.Source, "invalid event parameter object constraint")
			}
			if param.Source.FileName != event.Source.FileName || !param.Source.Range.ContainedBy(event.Source.Range) {
				report(param.Source, "event parameter provenance is outside its declaration")
			}
		}
	}
	if abi := class.COMEvents; abi != nil {
		unknown := [16]byte{0, 0, 0, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46}
		dispatch := [16]byte{0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46}
		if len(class.Events) == 0 || abi.Version < 1 || abi.Version > 4 || abi.IID == unknown || abi.IID == dispatch || class.COM != nil && abi.IID == ([16]byte{}) {
			report(class.Source, "invalid COM event contract identity, profile or empty source")
		}
	}
	seen := make(map[[2]uint32]bool)
	for _, h := range class.EventHandlers {
		key := [2]uint32{h.Field, h.Event.Column}
		event := program.Event(h.Event)
		if int(h.Field) >= len(class.Fields) || event == nil || h.Procedure == 0 || int(h.Procedure) > len(program.Procedures) || seen[key] {
			report(class.Source, "invalid or duplicate event handler binding")
			continue
		}
		seen[key] = true
		field, p := class.Fields[h.Field], program.Procedures[h.Procedure-1]
		first := 1
		if h.ControlIndex != nil {
			first++
		}
		if !field.WithEvents || field.Class != h.Event.Class || p == nil || p.Class != class.ID ||
			p.Receiver == 0 || p.ReturnType != (Type{Scalar: Void}) || len(p.Parameters) != len(event.Parameters)+first {
			report(class.Source, "event handler signature or source differs")
			continue
		}
		if h.ControlIndex != nil {
			id := p.Parameters[1]
			if *h.ControlIndex < 0 || id == 0 || int(id) > len(p.Slots) ||
				p.Slots[id-1].Type != (Type{Scalar: Integer}) || !p.Slots[id-1].ByRef || p.Slots[id-1].ParamArray {
				report(class.Source, "invalid control array event index")
				continue
			}
		}
		for i, param := range event.Parameters {
			id := p.Parameters[i+first]
			if id == 0 || int(id) > len(p.Slots) {
				report(class.Source, "invalid event handler parameter")
				continue
			}
			slot := p.Slots[id-1]
			if slot.Type != param.Type || slot.ByRef != param.ByRef || slot.ParamArray {
				report(class.Source, "event handler parameter differs")
			}
		}
	}
	for _, field := range class.Fields {
		if !field.WithEvents {
			continue
		}
		if field.Class == 0 || field.Class == class.ID || int(field.Class) > len(program.Classes) {
			report(field.Source, "WithEvents requires another event-producing class")
			continue
		}
		source := program.Classes[field.Class-1]
		if len(source.Events) == 0 || field.AutoClass != 0 || field.AutoNew != 0 || field.Builtin != 0 || len(field.Bounds) != 0 ||
			field.Type != DeclaredAs(field.Class) && field.Type != ViewOf(field.Class) {
			report(field.Source, "WithEvents requires a scalar field of another event-producing class without automatic construction")
		}
	}
}
