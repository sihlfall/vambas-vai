package llvm

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (m *module) publicSignature(class ir.ClassID, member ir.ProcedureID, field uint32, kind ir.InvocationKind, tag int, parameters []ir.InvocationParameter, metadata, declaredName string) string {
	entry := "null"
	for _, p := range m.program.Procedures {
		r := p.COMPublic
		if r != nil && r.Class == class && r.Field == field && r.Kind == kind && (field != 0 || r.Member == member) {
			entry = fmt.Sprintf("@vba.com.public%d", p.ID)
			break
		}
	}
	through := 0
	if len(parameters) == 0 && tag != 24 && (kind == ir.InvokeGet || kind == ir.InvokeMethod) {
		switch {
		case tag&0x2000 != 0:
			through = 1
		case tag == 9 && field != 0:
			through = 5
		case tag == 9:
			through = 3
		case tag == 12:
			through = 4
		default:
			through = 2
		}
	}
	if field != 0 {
		through |= 256
	}
	return fmt.Sprintf("%%vba.dispatch.signature {i32 %d,i32 %d,ptr %s,ptr %s,ptr %s,i32 %d}", tag, len(parameters), metadata, entry, m.cstring(declaredName), through)
}
