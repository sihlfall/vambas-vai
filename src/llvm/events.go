package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Native dispatch and COM sinks share these handler rows. Every field of a
// given source type uses the same event columns.
func (m *module) eventFieldMetadata(out *strings.Builder, class ir.ClassID, events *preparedClassEvents) {
	var fields []string
	for _, field := range events.fields {
		pointer := "null"
		count := 0
		if len(field.handlers) != 0 {
			pointer = fmt.Sprintf("@vba.class.event.handlers%d.%d", class, field.index)
			count = len(m.program.Classes[field.source-1].Events)
			entries := make([]string, count)
			for i := range entries {
				entries[i] = "ptr null"
			}
			for _, h := range field.handlers {
				entries[h.event.Column-1] = fmt.Sprintf("ptr @vba.event.c%d.h%d", class, h.thunk)
			}
			fmt.Fprintf(out, "%s = private constant [%d x ptr] [%s]\n", pointer, count, strings.Join(entries, ","))
		}
		fields = append(fields, fmt.Sprintf("%%vba.event.field { i64 ptrtoint (ptr getelementptr (i8, ptr getelementptr (%%vba.class%d, ptr null, i32 0, i32 %d), i64 %d) to i64), ptr @vba.class.type%d, i32 %d, ptr %s }", class, m.target.classFieldsIndex(), m.classLayouts[class].offsets[field.index], field.source, count, pointer))
	}
	fmt.Fprintf(out, "@vba.class.event.fields%d = private constant [%d x %%vba.event.field] [%s]\n", class, len(fields), strings.Join(fields, ","))
}

// Event storage is part of the fixed native prefix, before optional COM views.
// Class sizeof already includes pointer alignment from the native header, so
// these constant GEP expressions cover both pointer widths without runtime
// padding or registration-dependent event offsets.
func (m *module) eventLayoutMetadata(out *strings.Builder, class ir.ClassID, fields int, emitsEvents bool) string {
	slots := fields
	if emitsEvents {
		slots++
	}
	if slots == 0 {
		return "null"
	}
	payload := fmt.Sprintf("ptrtoint (ptr getelementptr (%%vba.class%d, ptr null, i32 1) to i64)", class)
	offset := func(slots int) string {
		if slots == 0 {
			return payload
		}
		return fmt.Sprintf("add (i64 %s, i64 %d)", payload, uint64(slots)*m.target.pointerBytes())
	}
	targets, subscribers := "0", "0"
	if fields != 0 {
		targets = payload
	}
	if emitsEvents {
		subscribers = offset(fields)
	}
	interfaceSources := "null"
	var sources []string
	for _, implemented := range m.program.Classes[class-1].Interfaces {
		if implemented.EventSource {
			sources = append(sources, fmt.Sprintf("ptr @vba.class.type%d", implemented.Class))
		}
	}
	if len(sources) != 0 {
		sources = append(sources, "ptr null")
		interfaceSources = fmt.Sprintf("@vba.class.event.interfaces%d", class)
		fmt.Fprintf(out, "%s = private constant [%d x ptr] [%s]\n", interfaceSources, len(sources), strings.Join(sources, ","))
	}
	pointer := fmt.Sprintf("@vba.class.event.layout%d", class)
	fmt.Fprintf(out, "%s = private constant %%vba.event.layout { i64 %s, i64 %s, i64 %s, ptr %s }\n", pointer, offset(slots), targets, subscribers, interfaceSources)
	return pointer
}

// Adapters preserve native value types and actual ByRef addresses. The runtime
// owns the forwarder and pins the receiver independently of the source slot.
func (m *module) eventThunks() string {
	var out strings.Builder
	for i, events := range m.classEvents {
		class := ir.ClassID(i + 1)
		for _, h := range events.handlers {
			event := m.program.Event(h.event)
			fmt.Fprintf(&out, "define internal i32 @vba.event.c%d.h%d(ptr %%error, ptr %%receiver, ptr %%arguments) {\nentry:\n", class, h.thunk)
			args := []string{"ptr %error", "ptr %receiver"}
			if h.controlIndex != nil {
				fmt.Fprintf(&out, " %%index = alloca i16, align 2\n %%element = call i16 @vbv_event_control_index(i16 %d)\n store i16 %%element, ptr %%index, align 2\n", *h.controlIndex)
				args = append(args, "ptr %index")
			}
			for j, p := range event.Parameters {
				fmt.Fprintf(&out, " %%a%d = getelementptr ptr, ptr %%arguments, i32 %d\n %%p%d = load ptr, ptr %%a%d\n", j, j, j, j)
				if p.ByRef {
					args = append(args, fmt.Sprintf("ptr %%p%d", j))
				} else {
					fmt.Fprintf(&out, " %%v%d = load %s, ptr %%p%d, align 1\n", j, m.scalar(p.Type), j)
					args = append(args, fmt.Sprintf("%s %%v%d", m.scalar(p.Type), j))
				}
			}
			fmt.Fprintf(&out, " %%status = call i32 %s(%s)\n ret i32 %%status\n}\n", stringValueProcedureName(m.program.Procedures[h.procedure-1]), strings.Join(args, ", "))
		}
	}
	for _, p := range m.program.Procedures {
		if p.Sender.IsZero() {
			continue
		}
		event := m.program.Event(p.Sender)
		fmt.Fprintf(&out, "define internal i32 %s(ptr %%error, ptr %%sink, ptr %%arguments, ptr %%conversion_locale) {\nentry:\n", comEventThunkName("send", p.Sender))
		args := []string{"ptr %error", "ptr %sink"}
		for i, param := range event.Parameters {
			fmt.Fprintf(&out, " %%a%d = getelementptr ptr, ptr %%arguments, i32 %d\n %%p%d = load ptr, ptr %%a%d\n", i, i, i, i)
			if param.ByRef {
				args = append(args, fmt.Sprintf("ptr %%p%d", i))
			} else {
				fmt.Fprintf(&out, " %%v%d = load %s, ptr %%p%d, align 1\n", i, m.scalar(param.Type), i)
				args = append(args, fmt.Sprintf("%s %%v%d", m.scalar(param.Type), i))
			}
		}
		args = append(args, "ptr %conversion_locale")
		fmt.Fprintf(&out, " %%status = call i32 %s(%s)\n ret i32 %%status\n}\n", procedureBodyName(p), strings.Join(args, ", "))
	}
	return out.String()
}

func (f *function) raiseEvent(in ir.Instruction, args []operand) {
	event := f.module.program.Event(in.Event)
	for i, p := range event.Parameters {
		address := args[i].text
		if !p.ByRef {
			address = fmt.Sprintf("%%event.value%d.%d", in.ID, i)
			f.line("store %s %s, ptr %s, align 1", f.scalar(p.Type), args[i].text, address)
		}
		f.line("%%event.arg%d.%d = getelementptr [%d x ptr], ptr %%event.args%d, i32 0, i32 %d", in.ID, i, len(args), in.ID, i)
		f.line("store ptr %s, ptr %%event.arg%d.%d", address, in.ID, i)
	}
	f.line("%%event.source%d = load ptr, ptr %s", in.ID, f.slots[f.procedure.Receiver])
	class := f.module.program.Classes[in.Event.Class-1]
	sender := "null"
	if f.module.target.windows() && class.COMEvents != nil && class.COM == nil {
		sender = comEventThunkName("send", in.Event)
	}
	f.line("%s = call i32 @vbv_raise_event_with_sender(ptr %%error, ptr %%event.source%d, i32 %d, ptr %s, ptr %%event.args%d, %s)", valueName(in.ID), in.ID, in.Event.Column, sender, in.ID, f.locale(in))
	f.pending(in)
}
