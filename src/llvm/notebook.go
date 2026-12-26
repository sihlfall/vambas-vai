package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

// EmitNotebook emits a project image when entry is zero. Otherwise it defines
// just the cell entry and imports the project's classes, globals and procedures.
// The caller must keep their IDs and ABI fixed for the lifetime of the image.
func EmitNotebook(program *ir.Program, triple string, entry ir.ProcedureID, sequence uint64) (string, []ir.Diagnostic) {
	return emit(program, Options{TargetTriple: triple}, &notebookEmission{entry: entry, sequence: sequence})
}

// NotebookCellSymbol is the lookup name for a compiled statement cell.
func NotebookCellSymbol(sequence uint64) string {
	return fmt.Sprintf("vambas_notebook_run_%d", sequence)
}

type notebookEmission struct {
	entry    ir.ProcedureID
	sequence uint64
}

func (n *notebookEmission) validate(p *ir.Program) []ir.Diagnostic {
	if len(p.Externals) != 0 {
		return []ir.Diagnostic{{Source: p.Externals[0].Source, Message: "Declare is unavailable in notebook sessions"}}
	}
	for _, class := range p.Classes {
		if class.NativePrefix != "" {
			return []ir.Diagnostic{{Source: class.Source, Message: "native class bindings are unavailable in notebook sessions"}}
		}
	}
	for _, proc := range p.Procedures {
		if proc.NativeSymbol != "" {
			return []ir.Diagnostic{{Source: proc.Source, Message: "native procedure bindings are unavailable in notebook sessions"}}
		}
	}
	if n.entry != 0 {
		if uint64(n.entry) > uint64(len(p.Procedures)) {
			return []ir.Diagnostic{{Message: "notebook cell procedure does not exist"}}
		}
		entry := p.Procedures[n.entry-1]
		if len(entry.Parameters) != 0 || entry.ReturnType.Scalar != ir.Void {
			return []ir.Diagnostic{{Source: entry.Source, Message: "notebook cell must be a parameterless Sub"}}
		}
	}
	return nil
}

func (m *module) notebookProject() bool {
	return m.notebook != nil && m.notebook.entry == 0
}

func (m *module) notebookCell() bool {
	return m.notebook != nil && m.notebook.entry != 0
}

func (m *module) projectLinkage() string {
	if m.notebookProject() {
		return ""
	}
	return "internal "
}

func (n *notebookEmission) hostEntry() string {
	if n.entry == 0 {
		return "define void @vambas_notebook_clear() {\nentry:\n  call void @vba.project.clear()\n  ret void\n}\n"
	}
	return fmt.Sprintf("define i32 @%s(ptr %%error) {\nentry:\n  %%status = call i32 %s(ptr %%error)\n  ret i32 %%status\n}\n",
		NotebookCellSymbol(n.sequence), procedureName(n.entry))
}

func (m *module) notebookProcedureImport(p *ir.Procedure) string {
	// Dispatch adapters are reachable through the project's class descriptors.
	if p.COMPublic != nil || p.COMReceiver != nil {
		return ""
	}
	parameters := []string{"ptr"}
	if p.ReturnType.Scalar != ir.Void {
		parameters = append(parameters, "ptr")
	}
	for _, id := range p.Parameters {
		parameters = append(parameters, m.procedureParameterType(p, p.Slots[id-1]))
	}
	if !p.Sender.IsZero() {
		parameters = append(parameters, "ptr")
	}
	var out strings.Builder
	fmt.Fprintf(&out, "declare i32 %s(%s)\n", procedureName(p.ID), strings.Join(parameters, ", "))
	if owners := variantOwnerParameters(p); len(owners) != 0 {
		for range owners {
			parameters = append(parameters, "ptr")
		}
		fmt.Fprintf(&out, "declare i32 %s(%s)\n", procedureBodyName(p), strings.Join(parameters, ", "))
	}
	return out.String()
}

func (m *module) notebookGlobalImports() string {
	var out strings.Builder
	for _, g := range m.program.Globals {
		fmt.Fprintf(&out, "@vba.g%d = external global %s\n", g.ID, m.scalar(g.Type))
	}
	return out.String()
}
