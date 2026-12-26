package llvm

import (
	"crypto/sha256"
	"fmt"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

func (m *module) classMetadata(classes []ir.ClassDefinition, declarations bool) string {
	if len(classes) == 0 {
		return ""
	}
	var out strings.Builder
	out.WriteString("%vba.object.type = type { i64, ptr, ptr, ptr, ptr, ptr, i64, ptr, ptr, i32, i64, ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr }\n%vba.interface = type { ptr, i64, ptr }\n%vba.object.view = type { ptr, ptr, ptr }\n%vba.interface.target = type { ptr, ptr }\n%vba.event.layout = type { i64, i64, i64, ptr }\n%vba.event.field = type { i64, ptr, i32, ptr }\ndeclare i32 @vbv_raise_event_with_sender(ptr, ptr, i32, ptr, ptr, ptr)\ndeclare i16 @vbv_event_control_index(i16)\n")
	if m.notebookCell() {
		fmt.Fprintf(&out, "@vba.project.classes = external constant [%d x ptr]\n", len(classes))
		for _, c := range classes {
			fmt.Fprintf(&out, "%%vba.class.fields%d = type %s\n", c.ID, nativeRecordStorageType(m.classLayouts[c.ID]))
			out.WriteString(m.classStorageType(c.ID))
			// A native object's class is identified by its descriptor address.
			// Every cell must use the descriptor from the loaded project.
			fmt.Fprintf(&out, "@vba.class.type%d = external constant %%vba.object.type\n", c.ID)
			fmt.Fprintf(&out, "@vba.class.iid%d = external constant [16 x i8]\n", c.ID)
		}
		return out.String()
	}
	shapes := make([]ir.RecordDefinition, len(classes))
	for i, c := range classes {
		shapes[i] = ir.RecordDefinition{ID: ir.RecordID(c.ID), Fields: c.Fields}
	}
	out.WriteString(m.shapeMetadata(shapes, "class.fields", declarations))
	var typePointers []string
	for _, c := range classes {
		typePointers = append(typePointers, fmt.Sprintf("ptr @vba.class.type%d", c.ID))
	}
	linkage := "private "
	if m.notebookProject() {
		linkage = ""
	}
	fmt.Fprintf(&out, "@vba.project.classes = %sconstant [%d x ptr] [%s]\ndeclare ptr @vbv_class_find(ptr,i64,ptr,i32)\ndefine ptr @vba_project_class_type(ptr %%name,i32 %%length) {\n %%type = call ptr @vbv_class_find(ptr @vba.project.classes,i64 %d,ptr %%name,i32 %%length)\n ret ptr %%type\n}\n", linkage, len(classes), strings.Join(typePointers, ","), len(classes))
	for _, c := range classes {
		// Local dispatch-interface identities are independent of allocation
		// addresses and target pointer width. Imported interfaces retain their IID.
		iid := m.classIID(c)
		var iidBytes []string
		for _, b := range iid {
			iidBytes = append(iidBytes, fmt.Sprintf("i8 %d", b))
		}
		fmt.Fprintf(&out, "@vba.class.iid%d = %sconstant [16 x i8] [%s]\n", c.ID, linkage, strings.Join(iidBytes, ","))
		reference := "null"
		if c.COM != nil {
			reference = fmt.Sprintf("@vba.class.reference%d", c.ID)
			var bytes []string
			for _, guid := range [][16]byte{c.COM.IID, c.COM.CLSID} {
				for _, b := range guid {
					bytes = append(bytes, fmt.Sprintf("i8 %d", b))
				}
			}
			implementation := m.implementedVTable(&out, c)
			fmt.Fprintf(&out, "%s = private constant { [32 x i8], ptr } { [32 x i8] [%s], ptr %s }, align 8\n", reference, strings.Join(bytes, ","), implementation)
		}
		namePointer, nameLength := "null", 0
		if !unnamedClass(c) {
			name := utf16.Encode([]rune(c.Name))
			units := make([]string, len(name))
			for i, u := range name {
				units[i] = fmt.Sprintf("i16 %d", u)
			}
			namePointer, nameLength = fmt.Sprintf("@vba.class.name%d", c.ID), len(name)
			fmt.Fprintf(&out, "%s = private constant [%d x i16] [%s]\n", namePointer, nameLength, strings.Join(units, ","))
		}
		out.WriteString(m.classStorageType(c.ID))
		var interfaces []string
		for i, iface := range c.Interfaces {
			methods := make([]string, m.interfaceSizes[iface.Class])
			for slot := range methods {
				methods[slot] = "ptr null"
			}
			for _, method := range iface.Methods {
				methods[m.interfaceSlots[method.Declaration]] = "ptr " + procedureEntryName(m.program.Procedures[method.Implementation-1])
			}
			fmt.Fprintf(&out, "@vba.class.interface%d.%d = private constant [%d x ptr] [%s]\n", c.ID, i, len(methods), strings.Join(methods, ","))
			interfaces = append(interfaces, fmt.Sprintf("%%vba.interface { ptr @vba.class.type%d, i64 %d, ptr @vba.class.interface%d.%d }", iface.Class, len(methods), c.ID, i))
		}
		fmt.Fprintf(&out, "@vba.class.interfaces%d = private constant [%d x %%vba.interface] [%s]\n", c.ID, len(interfaces), strings.Join(interfaces, ","))
		native := "null"
		if c.NativePrefix != "" {
			native = "@vbv_native_" + c.NativePrefix + "_state"
			// Generated code carries the address of the C descriptor without
			// loading any of its fields.
			fmt.Fprintf(&out, "%s = external constant i8\n", native)
		}
		initialize, terminate := "null", "null"
		if c.Initialize != 0 {
			initialize = procedureEntryName(m.program.Procedures[c.Initialize-1])
		}
		if c.Terminate != 0 {
			terminate = procedureEntryName(m.program.Procedures[c.Terminate-1])
		}
		events := &m.classEvents[c.ID-1]
		m.eventFieldMetadata(&out, c.ID, events)
		eventLayout := m.eventLayoutMetadata(&out, c.ID, len(events.fields), len(c.Events) != 0)
		dispose := "null"
		comEvents := "null"
		if c.COMEvents != nil && m.target.windows() {
			comEvents = m.comEventMetadata(&out, c, events)
		}
		dispatch := fmt.Sprintf("@vba.class.dispatch%d", c.ID)
		if !m.hasDispatchContract(c) {
			dispatch = "null"
		}
		fmt.Fprintf(&out, "@vba.class.type%d = %sconstant %%vba.object.type { i64 ptrtoint (ptr getelementptr (%%vba.class%d, ptr null, i32 1) to i64), ptr @vba.class.fields.type%d, ptr %s, ptr %s, ptr %s, ptr null, i64 %d, ptr @vba.class.interfaces%d, ptr %s, i32 %d, i64 %d, ptr @vba.class.event.fields%d, ptr %s, ptr %s, ptr %s, ptr @vba.class.iid%d, ptr %s, ptr %s, ptr %s }\n", c.ID, linkage, c.ID, c.ID, dispose, initialize, terminate, len(c.Interfaces), c.ID, namePointer, nameLength, len(events.fields), c.ID, eventLayout, dispatch, reference, c.ID, comEvents, m.classFieldCleanup(c), native)
	}
	return out.String()
}

func (m *module) classStorageType(id ir.ClassID) string {
	// The native object header, struct VbaObject in runtime/layer_01/objects.h:
	// COM vtable, reference count, kind, flags, descriptor.
	header := "ptr, i64, i32, i32, ptr"
	if m.target.aligned32() {
		// COM vtable, descriptor, reference count, the word that VB6 programs read
		// at ObjPtr + 16 (used, see VbaObject.vb6_word), flags, kind, padding.
		header = "ptr, ptr, i64, ptr, i32, i32, [4 x i8]"
	}
	return fmt.Sprintf("%%vba.class%d = type { %s, %%vba.class.fields%d }\n", id, header, id)
}

func (m *module) classIID(c ir.ClassDefinition) [16]byte {
	if c.NativeIID != ([16]byte{}) {
		return c.NativeIID
	}
	if c.COM != nil {
		return c.COM.IID
	}
	if public, ok := m.ocxIIDs[c.ID]; ok {
		return public
	}
	digest := sha256.Sum256([]byte("vambas.native-interface.v1\x00" + strings.ToLower(m.program.Name) + "\x00" + c.Source.FileName + "\x00" + strings.ToLower(c.Name)))
	var iid [16]byte
	copy(iid[:], digest[:16])
	iid[7] = (iid[7] & 15) | 0x80
	iid[8] = (iid[8] & 63) | 0x80
	return iid
}

// classCheck passes a native instance of exactly in.Class inline, comparing
// the shared native vtable and then the descriptor in the object header. The
// runtime call decides every other case: Nothing, foreign objects, implemented
// interfaces.
func (f *function) classCheck(in ir.Instruction, object string) {
	name := valueName(in.ID)
	slot := fmt.Sprintf("%%class.owner.slot%d", in.ID)
	owner := fmt.Sprintf("%%class.owner%d", in.ID)
	f.blocks[0].lines = append([]string{slot + " = alloca ptr"}, f.blocks[0].lines...)
	slow := fmt.Sprintf("call i32 @vbv_class_owner(ptr %s, ptr %s, ptr @vba.class.type%d)", slot, object, in.Class)
	f.module.intrinsics["vba_object_vtable"] = "@vba_object_vtable = external constant i8"
	header := fmt.Sprintf("class.header%d", in.ID)
	exact := fmt.Sprintf("class.exact%d", in.ID)
	runtime := fmt.Sprintf("class.runtime%d", in.ID)
	done := fmt.Sprintf("class.checked%d", in.ID)
	f.line("%%class.null%d = icmp eq ptr %s, null", in.ID, object)
	f.current.branch(fmt.Sprintf("%%class.null%d", in.ID), runtime, header)
	f.current = f.newBlock(header)
	f.line("%%class.vtable%d = load ptr, ptr %s, align 1", in.ID, object)
	f.line("%%class.native%d = icmp eq ptr %%class.vtable%d, @vba_object_vtable", in.ID, in.ID)
	f.current.branch(fmt.Sprintf("%%class.native%d", in.ID), exact, runtime)
	f.current = f.newBlock(exact)
	f.line("%%class.type.slot%d = getelementptr %%vba.class%d, ptr %s, i32 0, i32 %d", in.ID, in.Class, object, f.module.target.classTypeIndex())
	f.line("%%class.type%d = load ptr, ptr %%class.type.slot%d, align 1", in.ID, in.ID)
	f.line("%%class.same%d = icmp eq ptr %%class.type%d, @vba.class.type%d", in.ID, in.ID, in.Class)
	f.current.branch(fmt.Sprintf("%%class.same%d", in.ID), done, runtime)
	f.current = f.newBlock(runtime)
	f.line("store ptr null, ptr %s, align 1", slot)
	f.line("%%class.status%d = %s", in.ID, slow)
	f.line("%%class.runtime.owner%d = load ptr, ptr %s, align 1", in.ID, slot)
	f.current.jump(done)
	f.current = f.newBlock(done)
	f.line("%s = phi i32 [0, %%%s], [%%class.status%d, %%%s]", name, exact, in.ID, runtime)
	f.line("%s = phi ptr [%s, %%%s], [%%class.runtime.owner%d, %%%s]", owner, object, exact, in.ID, runtime)
	f.pending(in)
	result := f.results[in.ID]
	result.direct, result.value, result.callSlot = true, owner, ""
	f.results[in.ID] = result
}

func (f *function) interfaceCheck(in, call ir.Instruction, object string) {
	name := valueName(in.ID)
	slot := fmt.Sprintf("%%interface.slot%d", in.ID)
	f.blocks[0].lines = append([]string{slot + " = alloca %vba.interface.target"}, f.blocks[0].lines...)
	if f.interfaceMethods == nil {
		f.interfaceMethods = make(map[ir.ValueID]string)
	}
	f.interfaceMethods[call.ID] = slot
	f.line("%s = call i32 @vba.interface.resolve.p%d(ptr %s, ptr %s)", name, call.Callee, slot, object)
	f.pending(in)
	result := f.results[in.ID]
	result.direct, result.value, result.callSlot = true, object, ""
	f.results[in.ID] = result
}

// classFieldsIndex is the position of the fields record after the object header.
const classFieldsIndex = 5

func (m *module) retainSelectedObject(view operand) string {
	symbol := "vbv_object_retain"
	if m.program.Classes[view.typ.Class-1].COM != nil {
		// Foreign AddRef uses the same Err and LastDllError scope as QI.
		symbol = "vbv_marshal_call_retain"
		m.intrinsics[symbol] = "declare void @vbv_marshal_call_retain(ptr)"
	}
	return fmt.Sprintf("call void @%s(ptr %s)", symbol, view.text)
}

func (f *function) classInstruction(in ir.Instruction, args []operand) operand {
	name := valueName(in.ID)
	switch in.Op {
	case ir.OpEventStore:
		field := f.module.classEvents[in.Class-1].fieldIndices[in.Field]
		f.line("%s = call i32 @vbv_events_store_field(ptr %s, i64 %d, ptr %s)", name, args[0].text, field, args[1].text)
		f.pending(in)
	case ir.OpTypeOf:
		descriptor := "null"
		if in.Class != 0 {
			descriptor = fmt.Sprintf("@vba.class.type%d", in.Class)
		}
		f.line("%s = call i32 @vbv_typeof(ptr %%call%d, ptr %s, ptr %s, i32 %d)", name, in.ID, f.memory[in.Args[0]], descriptor, in.Integer)
		f.pending(in)
	case ir.OpClassNew:
		f.line("%s = call i32 @vbv_class_construct(ptr %%call%d, ptr @vba.class.type%d, ptr %%error)", name, in.ID, in.Class)
		f.pending(in)
	case ir.OpObjectAutoLoad:
		if in.Class != 0 {
			f.line("%s = call i32 @vbv_class_load(ptr %%call%d, ptr %s, ptr @vba.class.type%d, ptr %%error)", name, in.ID, args[0].text, in.Class)
		} else {
			f.line("%s = call i32 @vbv_object_load(ptr %%call%d, ptr %s, i32 %d)", name, in.ID, args[0].text, in.Integer)
		}
		f.pending(in)
	case ir.OpClassCheck:
		f.classCheck(in, args[0].text)
	case ir.OpClassCast, ir.OpClassCastMove:
		descriptor := "null"
		if in.Class != 0 {
			descriptor = fmt.Sprintf("@vba.class.type%d", in.Class)
		}
		callee := "vbv_class_cast"
		if in.Op == ir.OpClassCastMove {
			callee = "vbv_class_select_move"
			f.module.intrinsics[callee] = "declare i32 @vbv_class_select_move(ptr, ptr, ptr)"
		}
		f.line("%s = call i32 @%s(ptr %%call%d, ptr %s, ptr %s)", name, callee, in.ID, args[0].text, descriptor)
		f.pending(in)
		if in.Op == ir.OpClassCastMove {
			r := f.results[in.ID]
			r.success = []string{f.initializeStorage(f.memory[in.Args[0]], args[0].typ)}
			f.results[in.ID] = r
		}
	case ir.OpClassFieldRef:
		name = f.classFieldReference(in, args[0])
	}
	return operand{text: name, typ: in.Type}
}

// unnamedClass reports whether TypeName returns "Object" for c. VB6 control
// arrays and the collections Controls and Forms have a dispatch interface
// without a public class name:
// llvm/audits/object-values/2026-12-24-vb6-wine-parenthesized-objects.
func unnamedClass(c ir.ClassDefinition) bool {
	file := ast.SourceFileOf(c.Source.Node)
	if file == nil {
		return false
	}
	return file.DesignerControlArray ||
		file.ReferenceLibrary == "VB" && (c.Name == "ControlsCollection" || c.Name == "FormsCollection")
}
