package vbvaicli

import (
	"context"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"

	"sihlfall.ch/vambas-vai/internal/compilation"
	"sihlfall.ch/vambas-vai/internal/nativebuild"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/project"
)

var nativeOptions = []string{"optimization", "strip", "backend-arg", "linker-arg", "clang", "runtime", "workdir", "work", "o"}

func build(ctx context.Context, o *options, stdin io.Reader, stdout, stderr io.Writer) (int, error) {
	triple := ""
	if o.target != "" {
		target, err := nativebuild.ResolveTarget(o.target, 0)
		if err != nil {
			return 2, err
		}
		triple = target.Triple
	}
	check := o.command == "check"
	if check || o.ir || o.semanticIR {
		o.warnUnused(stderr, nativeOptions...)
	}
	if check || o.semanticIR {
		o.warnUnused(stderr, "o:ir")
	}
	if check {
		o.warnUnused(stderr, "o:semantic-ir", "entry", "buildmode")
	}
	result, err := compilation.Prepare(ctx, compilation.Options{
		Load: o.loadOptions(), Lower: o.lowerOptions(), TargetTriple: triple,
		Entry: o.entry, AutoEntry: !check, LLVM: !check && !o.semanticIR,
	}, stderr)
	if err != nil {
		return 1, err
	}
	if check {
		return 0, nil
	}
	target, err := nativebuild.ResolveTarget(result.TargetTriple, result.Semantic.PointerBits)
	if err != nil {
		return 2, err
	}
	result.TargetTriple = target.Triple
	mode := o.buildmode
	if mode == "" {
		switch result.Config.ProjectType {
		case "", "exe":
			mode = "exe"
		case project.ControlProject:
			mode = "ocx"
		case "oledll":
			mode = "dll"
		default:
			return 2, fmt.Errorf("project type %q is not supported by vbvai build", result.Config.ProjectType)
		}
	}
	if mode != "exe" && mode != "ocx" {
		return 2, fmt.Errorf("build mode %q is not implemented yet", mode)
	}
	if (mode == "ocx") != (result.Config.ProjectType == project.ControlProject) {
		return 2, fmt.Errorf("build mode %s conflicts with project type %q", mode, result.Config.ProjectType)
	}
	native := !o.ir && !o.semanticIR
	if native && mode != "exe" {
		return 2, fmt.Errorf("native %s linking is not implemented yet; use -ir to inspect the supported LLVM output", mode)
	}
	if o.command == "run" && !target.Runnable() {
		return 2, fmt.Errorf("target %s cannot execute on this host", target.Name)
	}
	semanticOutput, llvmOutput := o.semanticOutput, o.llvmOutput
	if o.semanticIR && semanticOutput == "" {
		semanticOutput = "-"
	}
	if o.ir && llvmOutput == "" {
		llvmOutput = "-"
	}
	if o.semanticIR {
		llvmOutput = ""
	}
	output := ""
	if native && o.command != "run" {
		output = o.output
		if output == "" {
			if strings.ContainsAny(result.Config.Name, "/\\") {
				return 2, fmt.Errorf("project name is not a valid output filename; use -o")
			}
			output = result.Config.Name + target.ExecutableSuffix()
		}
		if output == "-" {
			return 2, fmt.Errorf("native output requires a file path")
		}
	} else if o.command == "run" {
		o.warnUnused(stderr, "o")
	}
	if err := validateOutputs(result.Config, o, semanticOutput, llvmOutput, output); err != nil {
		return 2, err
	}
	if semanticOutput != "" {
		if err := writeText(semanticOutput, ir.Format(result.Semantic), stdout); err != nil {
			return 1, err
		}
	}
	if o.semanticIR {
		return 0, nil
	}
	text, err := result.EmitLLVM(stderr)
	if err != nil {
		return 1, err
	}
	if llvmOutput != "" {
		if err := writeText(llvmOutput, text, stdout); err != nil {
			return 1, err
		}
	}
	if o.ir {
		return 0, nil
	}
	if result.Entry == "" {
		return 2, fmt.Errorf("no startup procedure; specify -entry Module.Procedure or a project Startup")
	}
	work, cleanup, err := nativebuild.NewWork(o.workdir, o.work, stderr)
	if err != nil {
		return 1, err
	}
	defer cleanup()
	binary := filepath.Join(work, "program"+target.ExecutableSuffix())
	if err := nativebuild.Build(ctx, text, binary, nativebuild.Options{
		Target: target, Clang: o.clang, RuntimeDir: o.runtimeDir, Optimization: o.optimization,
		Strip:       o.strip,
		BackendArgs: o.backendArgs, LinkerArgs: o.linkerArgs, WorkDir: work, Diagnostics: stderr,
	}); err != nil {
		return 1, err
	}
	if o.command == "run" {
		command := exec.CommandContext(ctx, binary, o.programArgs...)
		command.Stdin, command.Stdout, command.Stderr = stdin, stdout, stderr
		if err := command.Run(); err != nil {
			if status, ok := err.(*exec.ExitError); ok && status.ExitCode() >= 0 {
				return status.ExitCode(), nil
			}
			return 1, err
		}
		return 0, nil
	}
	input, err := os.Open(binary)
	if err != nil {
		return 1, err
	}
	defer input.Close()
	if err := publish(output, input, 0755); err != nil {
		return 1, err
	}
	return 0, nil
}

func validateOutputs(config project.Config, o *options, outputs ...string) error {
	inputs := append([]string{config.ProjectFile, o.config}, config.ReferenceFiles...)
	inputs = append(inputs, config.FixtureFiles...)
	inputs = append(inputs, o.locale.Files...)
	for _, source := range config.Sources {
		inputs = append(inputs, source.FileName)
	}
	var active []string
	for _, output := range outputs {
		if output == "" {
			continue
		}
		for _, previous := range active {
			if samePath(output, previous) {
				return fmt.Errorf("active outputs require distinct destinations: %s", output)
			}
		}
		active = append(active, output)
		if output == "-" {
			continue
		}
		for _, input := range inputs {
			if samePath(output, input) {
				return fmt.Errorf("output would overwrite input %s", input)
			}
		}
		if info, err := os.Stat(output); err == nil && info.IsDir() {
			return fmt.Errorf("output is a directory: %s", output)
		}
	}
	return nil
}

func samePath(a, b string) bool {
	if a == "" || b == "" {
		return false
	}
	if a == "-" || b == "-" {
		return a == b
	}
	aa, err := filepath.Abs(a)
	if err != nil {
		return false
	}
	bb, err := filepath.Abs(b)
	if err != nil {
		return false
	}
	aa, bb = resolveParent(aa), resolveParent(bb)
	if aa == bb || runtime.GOOS == "windows" && strings.EqualFold(aa, bb) {
		return true
	}
	sa, err := os.Stat(aa)
	if err != nil {
		return false
	}
	sb, err := os.Stat(bb)
	return err == nil && os.SameFile(sa, sb)
}

// Resolve existing parents too: two new outputs may use different symlinked
// directories and still name the same destination before either file exists.
func resolveParent(path string) string {
	original := path
	tail := ""
	for {
		if resolved, err := filepath.EvalSymlinks(path); err == nil {
			return filepath.Join(resolved, tail)
		}
		parent := filepath.Dir(path)
		if parent == path {
			return original
		}
		tail = filepath.Join(filepath.Base(path), tail)
		path = parent
	}
}

func writeText(path, text string, stdout io.Writer) error {
	if path == "-" {
		_, err := io.WriteString(stdout, text)
		return err
	}
	return publish(path, strings.NewReader(text), 0644)
}

func publish(path string, input io.Reader, mode os.FileMode) error {
	if err := os.MkdirAll(filepath.Dir(path), 0755); err != nil {
		return err
	}
	file, err := os.CreateTemp(filepath.Dir(path), ".vbvai-output-*")
	if err != nil {
		return err
	}
	defer os.Remove(file.Name())
	if _, err := io.Copy(file, input); err != nil {
		file.Close()
		return err
	}
	if err := file.Chmod(mode); err != nil {
		file.Close()
		return err
	}
	if err := file.Close(); err != nil {
		return err
	}
	return os.Rename(file.Name(), path)
}
