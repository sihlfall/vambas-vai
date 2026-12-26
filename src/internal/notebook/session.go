// Package notebook compiles cells against the last accepted VBA project.
package notebook

import (
	"fmt"
	"slices"
	"strings"
	"unicode/utf8"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/compiler"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/llvm"
	"sihlfall.ch/vambas-vai/lowering"
)

const (
	projectName = "VambasNotebook"
	cellModule  = "VambasNotebookCell"
	cellFile    = "<cell>"
	cellPrefix  = "Option Explicit\nPrivate Sub Run()\n"
	sharedEntry = "VambasNotebookRun"
)

type Compilation struct {
	Action      string            `json:"action"`
	IR          string            `json:"ir,omitempty"`
	Entry       string            `json:"entry,omitempty"`
	Diagnostics []string          `json:"diagnostics,omitempty"`
	Transfers   []storageTransfer `json:"transfers,omitempty"`
}

type revision struct {
	modules  []moduleSource
	semantic *ir.Program
}

// Session keeps a candidate revision only until the host accepts its LLVM image.
type Session struct {
	active   revision
	pending  *revision
	nextCell uint64
}

func (s *Session) Accept() {
	if s.pending != nil {
		s.active = *s.pending
		s.pending = nil
	}
}

func (s *Session) Prepare(text string, triple string) Compilation {
	s.pending = nil
	if definition, ok := moduleDirective(text); ok {
		if !validModuleName(definition.name) {
			return compileError("Use %%module by itself, or give %%module or %%class a name and an optional --part Name.")
		}
		modules, span, changed, err := s.withDefinition(definition)
		if err != nil {
			return compileError(err.Error())
		}
		if !changed {
			return Compilation{Action: "none"}
		}
		result := s.prepareProject(modules, triple, span)
		if result.Action == "project" {
			result.Transfers = compatibleStorage(s.active.semantic, s.pending.semantic)
		}
		return result
	}
	if strings.EqualFold(strings.TrimSpace(text), "%reset") {
		return s.prepareProject(s.active.modules, triple, cellSpan{})
	}
	if strings.TrimSpace(text) == "" {
		return Compilation{Action: "none"}
	}

	sources, span, entryName := statementInputs(s.active.modules, text)
	program, semantic, diags := lower(sources, span)
	if len(diags) != 0 {
		return Compilation{Action: "error", Diagnostics: diags}
	}
	base := s.active.semantic
	var procedures []*ir.Procedure
	var globals []ir.Global
	procedureCount, classCount, recordCount := 1, 0, 0
	if base != nil {
		procedures, globals = base.Procedures, base.Globals
		procedureCount, classCount, recordCount = len(procedures), len(base.Classes), len(base.Records)
	}
	if len(semantic.Procedures) != procedureCount || len(semantic.Globals) != len(globals) ||
		len(semantic.Classes) != classCount || len(semantic.Records) != recordCount {
		return compileError("Use a %%module or %%class cell for declarations outside the statement procedure. Put Static variables in a module procedure.")
	}
	entry := slices.IndexFunc(semantic.Procedures, func(p *ir.Procedure) bool {
		return p.Name == entryName && p.Source.FileName == span.file
	})
	if entry == -1 {
		return compileError("A statement cell must contain only statements inside its generated Sub.")
	}
	// The project reserves the statement procedure's ID so that compiler-generated
	// procedures, including class dispatch adapters, retain their IDs in each cell.
	for i, p := range procedures {
		q := semantic.Procedures[i]
		if p.Name != q.Name || p.Source.FileName != q.Source.FileName || p.ReturnType != q.ReturnType ||
			!slices.EqualFunc(p.Parameters, q.Parameters, func(a, b ir.SlotID) bool {
				x, y := p.Slots[a-1], q.Slots[b-1]
				return x.Type == y.Type && x.ByRef == y.ByRef
			}) {
			return compileError("This cell changes the ABI of the loaded project. Put its declarations in a %%module cell.")
		}
	}
	for i, g := range globals {
		other := semantic.Globals[i]
		if g.Name != other.Name || g.Type != other.Type || g.Atomic != other.Atomic ||
			!slices.Equal(g.Bounds, other.Bounds) {
			return compileError("This cell changes the storage layout of the loaded project. Use a %%module cell.")
		}
	}
	s.nextCell++
	return emit(program, semantic, triple, semantic.Procedures[entry].ID, s.nextCell, span)
}

func statementInputs(modules []moduleSource, text string) ([]compiler.SourceFileInput, cellSpan, string) {
	sources := sourceInputs(modules)
	for i, module := range modules {
		if !module.shared {
			continue
		}
		prefix := module.file.Text + "\nPrivate Sub " + sharedEntry + "()\n"
		sources[i].Text = prefix + text + "\nEnd Sub\n"
		span := cellSpan{file: module.file.FileName, start: len(prefix), end: len(prefix) + len(text), statement: true}
		return sources, span, module.file.ModuleName + "." + sharedEntry
	}
	source := compiler.SourceFileInput{
		FileName: cellFile, ModuleName: cellModule, ModuleKind: ast.ModuleKindStandard,
		Text: cellPrefix + text + "\nEnd Sub\n",
	}
	span := cellSpan{file: cellFile, start: len(cellPrefix), end: len(cellPrefix) + len(text), statement: true}
	return append(sources, source), span, cellModule + ".Run"
}

func (s *Session) prepareProject(modules []moduleSource, triple string, edited cellSpan) Compilation {
	sources, _, _ := statementInputs(modules, "")
	program, semantic, diags := lower(sources, edited)
	if len(diags) != 0 {
		return Compilation{Action: "error", Diagnostics: diags}
	}
	result := emit(program, semantic, triple, 0, 0, edited)
	if result.Action == "project" {
		s.pending = &revision{modules: modules, semantic: semantic}
	}
	return result
}

func lower(sources []compiler.SourceFileInput, edited cellSpan) (*compiler.Program, *ir.Program, []string) {
	p := compiler.NewProgram(compiler.ProgramOptions{ProjectName: projectName, Sources: sources})
	semantic, diagnostics := lowering.Lower(p)
	var rendered []string
	for _, d := range diagnostics {
		rendered = append(rendered, diagnostic(d.File, d.Loc.Pos(), edited, d.Message))
	}
	return p, semantic, rendered
}

func emit(p *compiler.Program, semantic *ir.Program, triple string, entry ir.ProcedureID, sequence uint64, edited cellSpan) Compilation {
	text, diagnostics := llvm.EmitNotebook(semantic, triple, entry, sequence)
	if len(diagnostics) != 0 {
		rendered := make([]string, 0, len(diagnostics))
		for _, d := range diagnostics {
			rendered = append(rendered, diagnostic(p.SourceFile(d.Source.FileName), d.Source.Range.Pos(), edited, d.Message))
		}
		return Compilation{Action: "error", Diagnostics: rendered}
	}
	if entry == 0 {
		return Compilation{Action: "project", IR: text}
	}
	return Compilation{Action: "cell", IR: text, Entry: llvm.NotebookCellSymbol(sequence)}
}

func diagnostic(file *ast.SourceFile, offset int, edited cellSpan, message string) string {
	if file == nil {
		return message
	}
	offset = max(0, min(offset, len(file.Text)))
	prefix := file.Text[:offset]
	line := strings.Count(prefix, "\n") + 1
	column := utf8.RuneCountInString(prefix[strings.LastIndexByte(prefix, '\n')+1:]) + 1
	name := file.FileName
	if name == cellFile {
		line = max(1, line-2)
	} else if name == edited.file && offset >= edited.start {
		if edited.statement {
			name = cellFile
			line = strings.Count(file.Text[edited.start:offset], "\n") + 1
		} else if offset <= edited.end {
			line = strings.Count(file.Text[edited.start:offset], "\n") + 2
		}
	}
	return fmt.Sprintf("%s:%d:%d: %s", name, line, column, message)
}

func compileError(message string) Compilation {
	return Compilation{Action: "error", Diagnostics: []string{message}}
}
