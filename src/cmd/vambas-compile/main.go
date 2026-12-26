// vambas-compile loads the same project snapshot as the language server and emits
// verified semantic or LLVM IR. Native linking remains a separate LLVM tool invocation.
package main

import (
	"context"
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"

	"sihlfall.ch/vambas-vai/compat"
	"sihlfall.ch/vambas-vai/fixture"
	"sihlfall.ch/vambas-vai/internal/compilation"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/lowering"
	"sihlfall.ch/vambas-vai/preprocessor"
	"sihlfall.ch/vambas-vai/project"
)

func main() {
	if err := run(context.Background(), os.Args[1:], os.Stdout, os.Stderr); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

func run(ctx context.Context, args []string, stdout, stderr io.Writer) error {
	flags := flag.NewFlagSet("vambas-compile", flag.ContinueOnError)
	flags.SetOutput(stderr)
	conditional := preprocessor.RegisterFlags(flags)
	conversionLocale := vbalocale.RegisterFlags(flags)
	compatibility := compat.RegisterFlags(flags)
	uncheckedFloating := flags.Bool("unchecked-floating", false, "omit floating-point error checks (overflow, division by zero, NaN) on typed Single/Double operations")
	noDebugPrint := flags.Bool("no-debug-print", false, "suppress Debug.Print output and formatting, retaining expression evaluation")
	fixtures := fixture.RegisterFlags(flags)
	root := flags.String("root", "", "project directory (defaults to current directory when -project is omitted)")
	manifest := flags.String("project", "", "VB project manifest (.vbp)")
	encoding := flags.String("source-encoding", "auto", "source encoding: auto, utf8, windows1252")
	entry := flags.String("entry", "", "qualified parameterless procedure for native main, e.g. Main.Main (omit for a private module)")
	startup := flags.Bool("startup", false, "generate native main from the .vbp Startup form or Sub Main")
	emit := flags.String("emit", "llvm", "output representation: llvm, semantic-ir")
	output := flags.String("o", "-", "output filename, or - for stdout")
	target := flags.String("target", "", "LLVM target triple (x86 Linux, MinGW or wasm32)")
	var references []string
	var eventExports []lowering.COMEventExport
	flags.Func("com-events", "publish compiled event ABI for Class[=outgoing-IID] (repeatable)", func(value string) error {
		name, iid, _ := strings.Cut(value, "=")
		if name == "" {
			return fmt.Errorf("-com-events requires a class")
		}
		eventExports = append(eventExports, lowering.COMEventExport{Class: name, IID: iid})
		return nil
	})
	flags.Func("reference", "COM type library or portable JSON snapshot (repeatable)", func(value string) error { references = append(references, value); return nil })
	if err := flags.Parse(args); err != nil {
		if errors.Is(err, flag.ErrHelp) {
			return nil
		}
		return err
	}
	if flags.NArg() != 0 {
		return fmt.Errorf("unexpected positional arguments; select inputs with -root or -project")
	}
	if *emit != "llvm" && *emit != "semantic-ir" {
		return fmt.Errorf("unknown output representation %q; use llvm or semantic-ir", *emit)
	}
	if *emit == "semantic-ir" && (*entry != "" || *startup || *target != "") {
		return fmt.Errorf("-entry, -startup and -target require -emit=llvm")
	}
	if *startup && *entry != "" {
		return fmt.Errorf("-startup and -entry are mutually exclusive")
	}
	if *root == "" && *manifest == "" {
		*root = "."
	}
	result, err := compilation.Prepare(ctx, compilation.Options{
		Load: project.LoadOptions{ConversionLocale: *conversionLocale, Root: *root, ProjectFile: *manifest,
			SourceEncoding: *encoding, FixturePaths: *fixtures, ConditionalCompilation: *conditional, ReferencePaths: references},
		TargetTriple: *target, Entry: *entry, Startup: *startup, LLVM: *emit == "llvm",
		Lower: lowering.Options{Compatibility: *compatibility, COMEventExports: eventExports,
			UncheckedFloating: *uncheckedFloating, NoDebugPrint: *noDebugPrint},
	}, stderr)
	if err != nil {
		return err
	}
	config := result.Config
	var text string
	if *emit == "llvm" {
		text, err = result.EmitLLVM(stderr)
		if err != nil {
			return err
		}
	} else {
		text = ir.Format(result.Semantic)
	}
	if *output == "-" {
		_, err := io.WriteString(stdout, text)
		return err
	}
	path, err := filepath.Abs(*output)
	if err != nil {
		return err
	}
	// Output selection must never accidentally truncate a loaded source/manifest.
	for _, input := range config.Sources {
		if sameFile(path, input.FileName) {
			return fmt.Errorf("output would overwrite source %s", path)
		}
	}
	if sameFile(path, config.ProjectFile) {
		return fmt.Errorf("output would overwrite project manifest %s", path)
	}
	for _, reference := range append(append([]string(nil), config.ReferenceFiles...), config.FixtureFiles...) {
		if sameFile(path, reference) {
			return fmt.Errorf("output would overwrite COM reference %s", path)
		}
	}
	return os.WriteFile(path, []byte(text), 0644)
}

func sameFile(output, input string) bool {
	if output == input {
		return true
	}
	a, err := os.Stat(output)
	if err != nil {
		return false
	}
	b, err := os.Stat(input)
	return err == nil && os.SameFile(a, b)
}
