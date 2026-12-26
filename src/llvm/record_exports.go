package llvm

import (
	"fmt"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ir"
)

// An embedding host finds a source UDT by its module-qualified name, such as
// "Main.Row", and receives its native layout and compiled ownership
// (runtime/layer_01/records.h). Project records are never boxed in a Variant.
func (m *module) recordExports(records []ir.RecordDefinition) string {
	if len(records) == 0 {
		return ""
	}
	var out strings.Builder
	out.WriteString("%vba.record.export = type { ptr, i32, ptr, ptr }\n")
	var exports []string
	for _, r := range records {
		ownership := m.recordOwnership(r.ID)
		// Foreign storage has internal ownership metadata but is not a
		// source UDT that a host can discover by project type name.
		if r.ANSIOf != 0 || r.ByteWidth != 0 {
			continue
		}
		units := utf16.Encode([]rune(r.Name))
		values := make([]string, len(units))
		for i, u := range units {
			values[i] = fmt.Sprintf("i16 %d", u)
		}
		fmt.Fprintf(&out, "@vba.record.qualified.name%d = private constant [%d x i16] [%s]\n", r.ID, len(units), strings.Join(values, ","))
		exports = append(exports, fmt.Sprintf("%%vba.record.export { ptr @vba.record.qualified.name%d, i32 %d, ptr @vba.record.type%d, ptr %s }", r.ID, len(units), r.ID, ownership))
	}
	fmt.Fprintf(&out, "@vba.project.records = private constant [%d x %%vba.record.export] [%s]\ndeclare ptr @vbv_record_find(ptr,i64,ptr,i32)\ndefine ptr @vba_project_record(ptr %%name,i32 %%length) {\n %%record = call ptr @vbv_record_find(ptr @vba.project.records,i64 %d,ptr %%name,i32 %%length)\n ret ptr %%record\n}\n", len(exports), strings.Join(exports, ","), len(exports))
	return out.String()
}
