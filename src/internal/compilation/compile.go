// Package compilation prepares one project for compiler consumers without
// invoking a native toolchain or choosing output paths.
package compilation

import (
	"context"
	"fmt"
	"io"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/compiler"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/llvm"
	"sihlfall.ch/vambas-vai/lowering"
	"sihlfall.ch/vambas-vai/project"
)

type Options struct {
	Load         project.LoadOptions
	Lower        lowering.Options
	TargetTriple string
	Entry        string
	Startup      bool
	AutoEntry    bool
	LLVM         bool
}

type Result struct {
	Config       project.Config
	Program      *compiler.Program
	Semantic     *ir.Program
	TargetTriple string
	Entry        string
	WaitForForms bool
}

func Prepare(ctx context.Context, options Options, diagnostics io.Writer) (*Result, error) {
	if options.TargetTriple != "" {
		bits, err := llvm.TargetPointerBits(options.TargetTriple)
		if err != nil {
			return nil, err
		}
		options.Load.TargetPointerBits = bits
	}
	config, err := project.LoadConfigWithOptions(ctx, options.Load)
	if err != nil {
		return nil, err
	}
	for _, binding := range config.ObjectFixtures {
		fmt.Fprintf(diagnostics, "fixture %s => %s (%s)\n", binding.ProgID, binding.Factory, binding.Manifest)
	}
	if len(config.Sources) == 0 {
		return nil, fmt.Errorf("project contains no VBA source files")
	}
	if config.ProjectType == project.ControlProject {
		if options.Entry != "" || options.Startup {
			return nil, fmt.Errorf("a Type=Control project uses COM DLL exports and cannot use -entry or -startup")
		}
		if options.TargetTriple == "" && options.LLVM {
			options.TargetTriple = "i686-w64-windows-gnu"
			if config.ConditionalCompilation.Profile.PointerBits == 64 {
				options.TargetTriple = "x86_64-w64-windows-gnu"
			}
		}
	}
	if options.TargetTriple != "" {
		bits, _ := llvm.TargetPointerBits(options.TargetTriple)
		if bits != config.ConditionalCompilation.Profile.PointerBits {
			return nil, fmt.Errorf("LLVM target %s conflicts with the %d-bit source profile", options.TargetTriple, config.ConditionalCompilation.Profile.PointerBits)
		}
	}
	p, err := project.NewSession(config).Snapshot().Program(ctx)
	if err != nil {
		return nil, err
	}
	startup := options.Startup
	if options.AutoEntry && options.Entry == "" && config.ProjectType != project.ControlProject {
		if config.Startup != "" && config.Startup != "(None)" {
			startup = true
		} else {
			for _, file := range p.SourceFiles() {
				if file.ModuleKind != ast.ModuleKindStandard || file.ReferenceLibrary != "" || file.Fixture {
					continue
				}
				for _, node := range file.FunctionDeclarations.Nodes {
					d := node.AsFunctionDeclaration()
					if identifiers.Equal(d.Name().AsIdentifier().Text, "Main") && len(d.Parameters.Nodes) == 0 {
						if options.Entry != "" {
							return nil, fmt.Errorf("entry Main is ambiguous; use -entry Module.Main")
						}
						options.Entry = file.ModuleName + ".Main"
					}
				}
			}
		}
	}
	if startup {
		p, options.Entry, err = startupProgram(config, p)
		if err != nil {
			return nil, err
		}
	}
	if config.ProjectType == project.ControlProject {
		options.Lower.COMEventExports = ocxEventExports(p.SourceFiles(), options.Lower.COMEventExports)
	}
	semantic, ds := lowering.LowerWithOptions(p, options.Lower)
	if len(ds) != 0 {
		for _, d := range ds {
			diagnostic(diagnostics, d.File, d.Loc.Pos(), string(d.Code), d.Message)
		}
		return nil, fmt.Errorf("compilation failed with %d diagnostic(s)", len(ds))
	}
	r := &Result{Config: config, Program: p, Semantic: semantic, TargetTriple: options.TargetTriple, Entry: options.Entry}
	if startup && identifiers.Equal(config.Startup, "Sub Main") {
		for _, file := range p.SourceFiles() {
			r.WaitForForms = r.WaitForForms || file.NativeForm
		}
	}
	return r, nil
}

func (r *Result) EmitLLVM(diagnostics io.Writer) (string, error) {
	options := llvm.Options{TargetTriple: r.TargetTriple, WaitForForms: r.WaitForForms}
	if r.Config.ProjectType == project.ControlProject {
		options.OCX = ocxOptions(r.Semantic, uint16(r.Config.Application.Major), uint16(r.Config.Application.Minor))
	}
	if r.Entry != "" {
		for _, procedure := range r.Semantic.Procedures {
			if identifiers.Equal(procedure.Name, r.Entry) {
				options.Entry = procedure.ID
				break
			}
		}
		if options.Entry == 0 {
			return "", fmt.Errorf("entry procedure %q not found; use a qualified module.procedure name", r.Entry)
		}
	}
	text, ds := llvm.Emit(r.Semantic, options)
	if len(ds) != 0 {
		for _, d := range ds {
			diagnostic(diagnostics, ast.SourceFileOf(d.Source.Node), d.Source.Range.Pos(), "llvm", d.Message)
		}
		return "", fmt.Errorf("LLVM emission failed with %d diagnostic(s)", len(ds))
	}
	return text, nil
}

func diagnostic(out io.Writer, file *ast.SourceFile, pos int, code, message string) {
	if file == nil {
		fmt.Fprintf(out, "%s: %s\n", code, message)
		return
	}
	pos = max(0, min(pos, len(file.Text)))
	prefix := file.Text[:pos]
	line := strings.Count(prefix, "\n") + 1
	column := pos - strings.LastIndex(prefix, "\n")
	fmt.Fprintf(out, "%s:%d:%d: %s: %s\n", file.FileName, line, column, code, message)
}
