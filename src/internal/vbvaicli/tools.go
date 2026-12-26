package vbvaicli

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"os/exec"
	"runtime"
	"sort"

	"sihlfall.ch/vambas-vai/internal/nativebuild"
	"sihlfall.ch/vambas-vai/lsp"
	"sihlfall.ch/vambas-vai/typelib"
)

func targetHelp(out io.Writer) error {
	for _, target := range nativebuild.Targets() {
		fmt.Fprintf(out, "%s\t%s\n", target.Name, target.Triple)
	}
	fmt.Fprintln(out, "Native build modes: exe. OCX LLVM IR is supported for Type=Control projects; dll, xll and ocx linking are not implemented yet.")
	return nil
}

func environment(args []string, stdout, stderr io.Writer) int {
	values := map[string]string{
		"VBVAI_VERSION": Version, "VBVAI_TARGET": runtime.GOOS + "/" + runtime.GOARCH,
		"VBVAI_CLANG": nativebuild.Tool("clang"), "VBVAI_RUNTIME": nativebuild.DefaultRuntimeDir(),
		"VBA_WINDOWS_SYSROOT":      os.Getenv("VBA_WINDOWS_SYSROOT"),
		"VBA_WINDOWS_GCC_LIBDIR":   os.Getenv("VBA_WINDOWS_GCC_LIBDIR"),
		"VBA_WINDOWS32_SYSROOT":    os.Getenv("VBA_WINDOWS32_SYSROOT"),
		"VBA_WINDOWS32_GCC_LIBDIR": os.Getenv("VBA_WINDOWS32_GCC_LIBDIR"),
		"VBA_WASI_SYSROOT":         os.Getenv("VBA_WASI_SYSROOT"),
	}
	jsonOutput := false
	var keys []string
	for _, arg := range args {
		if arg == "-json" {
			jsonOutput = true
			continue
		}
		if _, ok := values[arg]; !ok {
			fmt.Fprintf(stderr, "vbvai env: unknown key %q\n", arg)
			return 2
		}
		keys = append(keys, arg)
	}
	if len(keys) == 0 {
		for key := range values {
			keys = append(keys, key)
		}
		sort.Strings(keys)
	}
	selected := make(map[string]string)
	for _, key := range keys {
		selected[key] = values[key]
	}
	if jsonOutput {
		if err := json.NewEncoder(stdout).Encode(selected); err != nil {
			fmt.Fprintln(stderr, err)
			return 1
		}
	} else {
		for _, key := range keys {
			if len(args) == 1 {
				fmt.Fprintln(stdout, values[key])
			} else {
				fmt.Fprintf(stdout, "%s=%q\n", key, values[key])
			}
		}
	}
	return 0
}

func tool(ctx context.Context, args []string, stdin io.Reader, stdout, stderr io.Writer) int {
	if len(args) == 0 {
		help("tool", stdout)
		return 0
	}
	var err error
	switch args[0] {
	case "lsp":
		if len(args) != 1 {
			fmt.Fprintln(stderr, "vbvai tool lsp takes no arguments")
			return 2
		}
		err = lsp.NewServer(stdin, stdout).Run(ctx)
	case "typelib":
		if len(args) != 2 {
			fmt.Fprintln(stderr, "usage: vbvai tool typelib library.tlb")
			return 2
		}
		library, e := typelib.Load(args[1])
		if e != nil {
			err = e
		} else {
			encoder := json.NewEncoder(stdout)
			encoder.SetIndent("", "  ")
			err = encoder.Encode(library)
		}
	case "clang", "llvm-ar", "ld.lld":
		command := exec.CommandContext(ctx, nativebuild.Tool(args[0]), args[1:]...)
		command.Stdin, command.Stdout, command.Stderr = stdin, stdout, stderr
		err = command.Run()
		if status, ok := err.(*exec.ExitError); ok && status.ExitCode() >= 0 {
			return status.ExitCode()
		}
	default:
		fmt.Fprintf(stderr, "vbvai: unknown tool %q\n", args[0])
		return 2
	}
	if err != nil {
		fmt.Fprintln(stderr, err)
		return 1
	}
	return 0
}
