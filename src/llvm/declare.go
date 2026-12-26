package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

func (m *module) declareSupport() string {
	if len(m.program.Externals) == 0 {
		return ""
	}
	var out strings.Builder
	for _, x := range m.program.Externals {
		fmt.Fprintf(&out, "@vba.declare.site%d = private global %%vba.declare.site zeroinitializer, align 8\n", x.ID)
	}
	out.WriteString("declare void @vbv_declare_capture_error(ptr)\ndeclare void @vbv_declare_finish(ptr)\n")
	if !m.variants {
		out.WriteString("declare ptr @vbv_invocation_error_push(ptr)\ndeclare void @vbv_invocation_error_pop(ptr)\n")
	}
	recordResults := make(map[ir.RecordID]bool)
	for _, proc := range m.program.Procedures {
		for _, statement := range proc.Statements {
			for _, in := range statement.Instructions {
				if in.Op == ir.OpDeclareRecordResultImport && m.podDeclareRecord(in.Type.Record) {
					recordResults[in.Type.Record] = true
				}
			}
		}
	}
	out.WriteString(m.nativeRecordCopies(recordResults))
	return out.String()
}
