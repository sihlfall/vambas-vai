package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// Globals own values for the project's lifetime, independently of activations.
// Every global has static storage, as in VB6 native code: fixed arrays included,
// so no activation checks or performs project setup. Hosts may explicitly
// clear/reset a quiescent project. Native main performs this on both success
// and failure.
func (m *module) projectGlobals(globals []ir.Global, errors, files, declares, random bool) string {
	if len(globals) == 0 && !errors && !files && !declares && !random {
		return ""
	}
	var out strings.Builder
	for _, g := range globals {
		if len(g.Bounds) != 0 {
			out.WriteString(m.staticArrayGlobal(g))
			continue
		}
		fmt.Fprintf(&out, "@vba.g%d = %sglobal %s %s", g.ID, m.projectLinkage(), m.scalar(g.Type), zero(g.Type))
		if g.Atomic {
			fmt.Fprintf(&out, ", align %d", ir.AtomicAlignment(g.Type))
		}
		out.WriteByte('\n')
	}
	if declares {
		out.WriteString("declare void @vbv_declare_clear()\n")
	}
	if random {
		out.WriteString("declare void @vbv_rnd_reset()\n")
	}
	out.WriteString("define internal void @vba.project.clear() {\nentry:\n")
	if errors {
		out.WriteString("  call void @vbv_err_reset()\n")
	}
	for i := len(globals) - 1; i >= 0; i-- {
		g := globals[i]
		if len(g.Bounds) != 0 {
			// Fixed-array Erase: release elements in place and keep the storage.
			if !m.variants {
				m.intrinsics["vbv_array_erase_compiled"] = "declare i32 @vbv_array_erase_compiled(ptr,ptr)"
			}
			fmt.Fprintf(&out, "  %%reset.g%d = call i32 @vbv_array_erase_compiled(ptr @vba.g%d, ptr %s)\n", g.ID, g.ID, m.arrayOperations(g.Type))
			continue
		}
		if ir.Managed(g.Type) {
			callee := "vba.str.clear"
			if ir.IsObject(g.Type) {
				callee = "vbv_object_clear"
			}
			if g.Type.Scalar == ir.Variant {
				callee = "vbv_variant_clear"
			}
			if ir.Array(g.Type) {
				fmt.Fprintf(&out, "  call void @vbv_array_clear_compiled(ptr @vba.g%d, ptr %s)\n", g.ID, m.arrayOperations(g.Type))
			} else if g.Type.Scalar == ir.Record {
				if dispose := m.recordDisposal(g.Type.Record); dispose != "" {
					fmt.Fprintf(&out, "  call void %s(ptr @vba.g%d)\n", dispose, g.ID)
				}
			} else {
				fmt.Fprintf(&out, "  call void @%s(ptr @vba.g%d)\n", callee, g.ID)
			}
		}
		if g.Atomic {
			fmt.Fprintf(&out, "  store atomic %s %s, ptr @vba.g%d seq_cst, align %d\n", m.scalar(g.Type), zero(g.Type), g.ID, ir.AtomicAlignment(g.Type))
		} else if g.Type.Scalar == ir.Record {
			fmt.Fprintf(&out, "  %s\n", m.recordClear(fmt.Sprintf("@vba.g%d", g.ID), g.Type.Record))
		} else {
			fmt.Fprintf(&out, "  store %s %s, ptr @vba.g%d, align 1\n", m.scalar(g.Type), zero(g.Type), g.ID)
		}
	}
	if files {
		out.WriteString("  call void @vbv_file_reset()\n")
	}
	if declares {
		out.WriteString("  call void @vbv_declare_clear()\n")
	}
	if random {
		out.WriteString("  call void @vbv_rnd_reset()\n")
	}
	out.WriteString("  ret void\n}\n")
	return out.String()
}

// staticArrayGlobal places a fixed array's prefixed descriptor and zeroed
// elements in static data, as VB6 native code does. Module-level controls on
// both reference hosts have features STATIC | FIXED, without EMBEDDED.
func (m *module) staticArrayGlobal(g ir.Global) string {
	field := ir.RecordField{Type: g.Type, Bounds: g.Bounds}
	bytes, prefix, dataOffset := m.inlineArrayDescriptor(field, 0x2|0x10) // STATIC | FIXED.
	size, _ := m.target.recordFieldLayout(m.program.Records, field, m.recordLayouts)
	head, tail := bytes[:prefix+dataOffset], bytes[prefix+dataOffset+int(m.target.pointerBytes()):]
	var out strings.Builder
	fmt.Fprintf(&out, "@vba.g%d.data = %sglobal [%d x i8] zeroinitializer, align 16\n", g.ID, m.projectLinkage(), size)
	fmt.Fprintf(&out, "@vba.g%d.descriptor = internal global <{ [%d x i8], ptr, [%d x i8] }> <{ [%d x i8] c\"%s\", ptr @vba.g%d.data, [%d x i8] c\"%s\" }>, align 8\n",
		g.ID, len(head), len(tail), len(head), escapeBytes(head), g.ID, len(tail), escapeBytes(tail))
	fmt.Fprintf(&out, "@vba.g%d = %sglobal ptr getelementptr inbounds (i8, ptr @vba.g%d.descriptor, i64 %d)\n", g.ID, m.projectLinkage(), g.ID, prefix)
	return out.String()
}
