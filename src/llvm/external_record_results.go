package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Plain compatible results need only semantic field copying. This predicate
// selects transformation work, never stack or heap placement.
func (m *module) podDeclareRecord(id ir.RecordID) bool {
	p := m.recordProfile(id)
	return p.natural && p.direct && m.program.Records[id-1].PlainData
}

// Bound the total foreign result buffers reserved in one procedure's frame.
// Storage placement is independent of field ownership and transformation.
const recordResultStackBudget uint64 = 4096

func (f *function) prepareRecordResult(in ir.Instruction) {
	if !f.module.recordProfile(in.Type.Record).natural {
		f.results[in.ID] = result{condition: "true", status: "13", value: "zeroinitializer", direct: true, recordError: true, source: in.Source}
		return
	}
	buffer, stack := f.recordResultStorage[in.ID]
	heap, condition, status := "null", "false", "0"
	if !stack {
		buffer = fmt.Sprintf("%%record.result.heap%d", in.ID)
		f.line("%s = call ptr @malloc(%s %d)", buffer, f.module.target.sizeType(), f.module.recordLayouts[in.Type.Record].size)
		condition = fmt.Sprintf("%%record.result.missing%d", in.ID)
		f.line("%s = icmp eq ptr %s, null", condition, buffer)
		heap, status = buffer, "7"
	}
	owner := fmt.Sprintf("%%record.result.owner%d", in.ID)
	f.line("%%record.result.buffer%d = insertvalue %%vba.declare.record.result zeroinitializer, ptr %s, 0, 0", in.ID, buffer)
	f.line("%s = insertvalue %%vba.declare.record.result %%record.result.buffer%d, ptr %s, 1", owner, in.ID, heap)
	f.results[in.ID] = result{
		condition: condition, status: status, value: owner, direct: true,
		recordError: !stack, source: in.Source,
		success: []string{f.initializeStorage(buffer, ir.Type{Scalar: ir.Record, Record: in.Type.Record})},
	}
}

func (m *module) recordResultRelease(id ir.RecordID) string {
	name := fmt.Sprintf("@vba.record.result.release%d", id)
	if m.recordResultReleases[id] {
		return name
	}
	if m.recordResultReleases == nil {
		m.recordResultReleases = make(map[ir.RecordID]bool)
	}
	m.recordResultReleases[id] = true
	var out strings.Builder
	fmt.Fprintf(&out, "define internal void %s(ptr %%owner) alwaysinline {\nentry:\n", name)
	out.WriteString(" %saved = load %vba.declare.record.result, ptr %owner, align 1\n %active = extractvalue %vba.declare.record.result %saved, 0, 1\n %busy = icmp ne i32 %active, 0\n br i1 %busy, label %done, label %clear\nclear:\n %heap = extractvalue %vba.declare.record.result %saved, 1\n %allocation = getelementptr %vba.declare.record.result, ptr %owner, i32 0, i32 1\n store ptr null, ptr %allocation, align 1\n")
	if m.recordProfile(id).natural && !m.podDeclareRecord(id) {
		m.intrinsics["vbv_record_buffer_clear"] = "declare void @vbv_record_buffer_clear(ptr,ptr)"
		fmt.Fprintf(&out, " call void @vbv_record_buffer_clear(ptr %%owner, ptr %s)\n", m.unicodeRecordAdapter(id))
	} else {
		out.WriteString(" store %vba.declare.record.result zeroinitializer, ptr %owner, align 1\n")
	}
	out.WriteString(" %allocated = icmp ne ptr %heap, null\n br i1 %allocated, label %free, label %done\nfree:\n call void @free(ptr %heap)\n br label %done\ndone:\n ret void\n}\n")
	m.recordHelpers = append(m.recordHelpers, out.String())
	return name
}

// Aggregate results use the prepared resource buffer, on the stack or heap. Store
// register returns only after the caller captures LastDllError immediately.
func (f *function) invokeRecordResult(in ir.Instruction, id ir.RecordID, arguments []string) {
	size := f.module.recordLayouts[id].size
	if size == 1 || size == 2 || size == 4 || size == 8 {
		f.line("%%external.return%d = call %s i%d %%external.function%d(%s)", in.ID, f.module.target.foreignCC(), size*8, in.ID, strings.Join(arguments, ", "))
		return
	}
	hidden := fmt.Sprintf("ptr %%external.record.buffer%d", in.ID)
	if f.module.target.pointerBits == 32 {
		hidden = fmt.Sprintf("ptr sret(i8) align 1 %%external.record.buffer%d", in.ID)
	}
	arguments = append([]string{hidden}, arguments...)
	f.line("call %s void %%external.function%d(%s)", f.module.target.foreignCC(), in.ID, strings.Join(arguments, ", "))
}

// Copy semantic fields, leaving padding zero as the existing foreign-record
// import does. Loops keep inline record arrays compact, independent of bounds.
func (m *module) nativeRecordCopies(roots map[ir.RecordID]bool) string {
	var out strings.Builder
	emitted := make(map[ir.RecordID]bool)
	var emit func(ir.RecordID)
	emit = func(id ir.RecordID) {
		if emitted[id] {
			return
		}
		emitted[id] = true
		r := m.program.Records[id-1]
		layout := m.target.recordLayout(m.program.Records, id, make(map[ir.RecordID]recordLayout))
		m.intrinsics["llvm.memset.p0.i64"] = "declare void @llvm.memset.p0.i64(ptr, i8, i64, i1 immarg)"
		m.intrinsics["llvm.memcpy.p0.p0.i64"] = "declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1 immarg)"
		fmt.Fprintf(&out, "define internal void @vba.external.record.copy%d(ptr %%out, ptr %%in) {\nentry:\n call void @llvm.memset.p0.i64(ptr %%out, i8 0, i64 %d, i1 false)\n", id, layout.size)
		previous := "entry"
		for i, f := range r.Fields {
			t := f.Type
			if ir.Array(t) {
				t = ir.ElementType(t)
			}
			fmt.Fprintf(&out, " %%out%d = getelementptr i8, ptr %%out, i64 %d\n %%in%d = getelementptr i8, ptr %%in, i64 %d\n", i, layout.offsets[i], i, layout.offsets[i])
			if t.Scalar != ir.Record {
				fmt.Fprintf(&out, " call void @llvm.memcpy.p0.p0.i64(ptr %%out%d, ptr %%in%d, i64 %d, i1 false)\n", i, i, layout.sizes[i])
			} else if len(f.Bounds) == 0 {
				fmt.Fprintf(&out, " call void @vba.external.record.copy%d(ptr %%out%d, ptr %%in%d)\n", t.Record, i, i)
			} else {
				child := m.target.recordLayout(m.program.Records, t.Record, make(map[ir.RecordID]recordLayout))
				fmt.Fprintf(&out, " br label %%loop%d\nloop%d:\n %%index%d = phi i64 [0, %%%s], [%%next%d, %%loop%d]\n %%offset%d = mul i64 %%index%d, %d\n %%element.out%d = getelementptr i8, ptr %%out%d, i64 %%offset%d\n %%element.in%d = getelementptr i8, ptr %%in%d, i64 %%offset%d\n call void @vba.external.record.copy%d(ptr %%element.out%d, ptr %%element.in%d)\n %%next%d = add i64 %%index%d, 1\n %%done%d = icmp eq i64 %%next%d, %d\n br i1 %%done%d, label %%after%d, label %%loop%d\nafter%d:\n", i, i, i, previous, i, i, i, i, child.size, i, i, i, i, i, i, t.Record, i, i, i, i, i, i, layout.sizes[i]/child.size, i, i, i, i)
				previous = fmt.Sprintf("after%d", i)
			}
		}
		out.WriteString(" ret void\n}\n")
		for _, f := range r.Fields {
			t := f.Type
			if ir.Array(t) {
				t = ir.ElementType(t)
			}
			if t.Scalar == ir.Record {
				emit(t.Record)
			}
		}
	}
	// Record IDs give reproducible output despite shared/nested shapes.
	for _, r := range m.program.Records {
		if roots[r.ID] {
			emit(r.ID)
		}
	}
	return out.String()
}
