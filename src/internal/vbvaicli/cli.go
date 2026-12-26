// Package vbvaicli implements the public vbvai command without spawning the
// legacy vambas-* executables.
package vbvaicli

import (
	"context"
	"fmt"
	"io"
)

// Version may be supplied with -ldflags=-X=sihlfall.ch/vambas-vai/internal/vbvaicli.Version=VERSION.
var Version = "devel"

func Run(ctx context.Context, args []string, stdin io.Reader, stdout, stderr io.Writer) int {
	if len(args) == 0 || args[0] == "-h" || args[0] == "-help" || args[0] == "--help" {
		help("", stdout)
		return 0
	}
	command := args[0]
	if command == "help" {
		if len(args) > 2 {
			fmt.Fprintln(stderr, "vbvai help accepts one topic")
			return 2
		}
		topic := ""
		if len(args) == 2 {
			topic = args[1]
		}
		if err := help(topic, stdout); err != nil {
			fmt.Fprintln(stderr, err)
			return 2
		}
		return 0
	}
	if command == "version" || command == "-version" || command == "--version" {
		if len(args) != 1 {
			fmt.Fprintf(stderr, "vbvai %s takes no arguments\n", command)
			return 2
		}
		fmt.Fprintln(stdout, "vbvai", Version)
		return 0
	}
	if command == "env" {
		return environment(args[1:], stdout, stderr)
	}
	if command == "tool" {
		return tool(ctx, args[1:], stdin, stdout, stderr)
	}
	if command != "build" && command != "run" && command != "test" && command != "check" {
		fmt.Fprintf(stderr, "vbvai: unknown command %q; use vbvai help\n", command)
		return 2
	}
	o, err := parseOptions(command, args[1:])
	if err != nil {
		fmt.Fprintf(stderr, "vbvai: %v\n", err)
		return 2
	}
	if o.help {
		help(command, stdout)
		return 0
	}
	code := 0
	if command == "test" {
		code, err = test(ctx, o, stdout, stderr)
	} else {
		code, err = build(ctx, o, stdin, stdout, stderr)
	}
	if err != nil {
		fmt.Fprintf(stderr, "vbvai: %v\n", err)
	}
	return code
}

func help(topic string, out io.Writer) error {
	switch topic {
	case "":
		fmt.Fprint(out, `vbvai builds and tests VB6/VBA projects.

Usage: vbvai <command> [options] [project]
       vbvai --version

Commands:
  build     compile and link a native executable, or emit IR
  run       build a temporary executable and run it
  test      discover, compile and run BASIC tests
  check     validate a project without native tools
  env       show toolchain paths and effective host defaults
  version   show the compiler version
  tool      run lsp, typelib or a bundled backend tool
  help      show command or topic help

A project is a directory or a .vbp file; it defaults to the current directory.
Recursive ./... selection is deferred. Use vbvai help <command> for details.
Additional topics: targets, config.
`)
	case "build", "run", "test", "check":
		fmt.Fprintf(out, "Usage: vbvai %s [options] [project]\n", topic)
		if topic == "run" {
			fmt.Fprintln(out, "Arguments after the project (optionally after --) are passed to the program.")
		}
		if topic == "build" {
			fmt.Fprint(out, "Build flags may appear before or after the project. -O0, -O1, -O2, -O3, -Os and -Oz select backend optimization.\n-ir and -semantic-ir stop at their respective stages and default to stdout.\n-o:ir and -o:semantic-ir save intermediate representations without stopping a normal build.\n")
		}
		o := newOptions(topic)
		o.flags.SetOutput(out)
		o.flags.PrintDefaults()
	case "targets":
		return targetHelp(out)
	case "config":
		fmt.Fprint(out, `Use -config FILE [-config-profile NAME]. JSON format:
{
  "options": {"optimization": "O2", "target": "windows/amd64"},
  "profiles": {
    "debug": {"optimization": "O0", "work": true},
    "release": {"optimization": "O2", "strip": true}
  }
}
Option names match the command-line flag names without the leading hyphen.
Repeatable options accept arrays. Defaults < config options < selected profile < command line.
Paths in the configuration are relative to its directory. Bare tool names use PATH.
The language -profile is independent of -config-profile. No configuration file is loaded implicitly.
`)
	case "env":
		fmt.Fprintln(out, "Usage: vbvai env [-json] [KEY ...]")
	case "version":
		fmt.Fprintln(out, "Usage: vbvai version (or vbvai --version)")
	case "tool":
		fmt.Fprintln(out, "Usage: vbvai tool <lsp|typelib|clang|llvm-ar|ld.lld> [arguments]")
	default:
		return fmt.Errorf("unknown help topic %q", topic)
	}
	return nil
}
