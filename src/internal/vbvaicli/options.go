package vbvaicli

import (
	"flag"
	"fmt"
	"io"
	"path/filepath"
	"regexp"
	"strings"
	"time"

	"sihlfall.ch/vambas-vai/compat"
	"sihlfall.ch/vambas-vai/fixture"
	"sihlfall.ch/vambas-vai/internal/nativebuild"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/lowering"
	"sihlfall.ch/vambas-vai/preprocessor"
	"sihlfall.ch/vambas-vai/project"
)

type options struct {
	flags                                              *flag.FlagSet
	set                                                map[string]bool
	command, input                                     string
	programArgs                                        []string
	config, configProfile                              string
	optimization, target, buildmode, entry             string
	output, llvmOutput, semanticOutput                 string
	clang, runtimeDir, workdir                         string
	backendArgs, linkerArgs, references                []string
	eventExports                                       []lowering.COMEventExport
	conditional                                        *preprocessor.Settings
	locale                                             *vbalocale.Settings
	compatibility                                      *compat.Settings
	fixtures                                           *[]string
	encoding                                           string
	ir, semanticIR, work, help, strip                  bool
	uncheckedFloating, noDebugPrint                    bool
	runPattern, category, lifecycle, junit, jsonReport string
	testIDs                                            []string
	timeout                                            time.Duration
	json, list                                         bool
}

func newOptions(command string) *options {
	o := &options{command: command, set: map[string]bool{}}
	f := flag.NewFlagSet("vbvai "+command, flag.ContinueOnError)
	f.SetOutput(io.Discard)
	o.flags = f
	o.conditional = preprocessor.RegisterFlags(f)
	o.locale = vbalocale.RegisterFlags(f)
	o.compatibility = compat.RegisterFlags(f)
	o.fixtures = fixture.RegisterFlags(f)
	f.StringVar(&o.config, "config", "", "compiler configuration JSON file")
	f.StringVar(&o.configProfile, "config-profile", "", "named configuration profile")
	f.StringVar(&o.optimization, "optimization", "O0", "optimization: O0, O1, O2, O3, Os, Oz (also -O0, -O2, etc.)")
	f.StringVar(&o.target, "target", "", "platform/architecture or LLVM target triple")
	f.StringVar(&o.buildmode, "buildmode", "", "artifact kind (exe; dll, xll and ocx linking are reserved)")
	f.StringVar(&o.entry, "entry", "", "qualified parameterless entry procedure; defaults to project startup or Main")
	f.StringVar(&o.output, "o", "", "final native output file")
	f.StringVar(&o.llvmOutput, "o:ir", "", "LLVM IR output file, or - for stdout")
	f.StringVar(&o.semanticOutput, "o:semantic-ir", "", "semantic IR output file, or - for stdout")
	f.BoolVar(&o.ir, "ir", false, "stop at LLVM IR, writing to stdout unless -o:ir is set")
	f.BoolVar(&o.semanticIR, "semantic-ir", false, "stop at semantic IR, writing to stdout unless -o:semantic-ir is set")
	f.StringVar(&o.clang, "clang", "", "Clang executable (defaults to bundled toolchain, then PATH)")
	f.StringVar(&o.runtimeDir, "runtime", "", "native runtime directory")
	f.StringVar(&o.workdir, "workdir", "", "parent directory for temporary build directories")
	f.BoolVar(&o.work, "work", false, "retain the temporary build directory and print its path to stderr")
	f.BoolVar(&o.strip, "strip", false, "strip debug information and ordinary symbols from the final executable")
	f.StringVar(&o.encoding, "source-encoding", "auto", "source encoding: auto, utf8, windows1252")
	f.BoolVar(&o.uncheckedFloating, "unchecked-floating", false, "omit floating-point error checks")
	f.BoolVar(&o.noDebugPrint, "no-debug-print", false, "suppress Debug.Print while retaining expression evaluation")
	listFlag := func(name string, values *[]string, description string) {
		f.Func(name, description, func(value string) error { *values = append(*values, value); return nil })
	}
	listFlag("backend-arg", &o.backendArgs, "backend argument (repeatable)")
	listFlag("linker-arg", &o.linkerArgs, "linker argument (repeatable)")
	listFlag("reference", &o.references, "COM type library or portable JSON reference (repeatable)")
	f.Func("com-events", "publish Class[=outgoing-IID] (repeatable)", func(value string) error {
		name, iid, _ := strings.Cut(value, "=")
		if name == "" {
			return fmt.Errorf("requires Class[=outgoing-IID]")
		}
		o.eventExports = append(o.eventExports, lowering.COMEventExport{Class: name, IID: iid})
		return nil
	})
	if command == "test" {
		f.StringVar(&o.runPattern, "run", "", "regular expression selecting qualified test names")
		f.StringVar(&o.category, "category", "", "test category")
		listFlag("test-id", &o.testIDs, "exact qualified test ID (repeatable)")
		f.BoolVar(&o.json, "json", false, "write test-result events as JSON lines to stdout")
		f.BoolVar(&o.list, "list", false, "list selected tests without compiling or executing")
		f.StringVar(&o.jsonReport, "json-report", "", "write the complete JSON report to a file")
		f.StringVar(&o.junit, "junit", "", "write JUnit XML to a file")
		f.StringVar(&o.lifecycle, "lifecycle", "strict", "test lifecycle: strict or rubberduck")
		f.DurationVar(&o.timeout, "timeout", 30*time.Second, "maximum execution time per test module")
	}
	f.BoolVar(&o.help, "help", false, "show command help")
	f.BoolVar(&o.help, "h", false, "show command help")
	return o
}

func parseOptions(command string, args []string) (*options, error) {
	o := newOptions(command)
	var inputs []string
	for i := 0; i < len(args); i++ {
		word := args[i]
		if word == "--" {
			inputs = append(inputs, args[i+1:]...)
			break
		}
		if !strings.HasPrefix(word, "-") || word == "-" {
			inputs = append(inputs, word)
			if command == "run" {
				o.programArgs = append([]string(nil), args[i+1:]...)
				if len(o.programArgs) != 0 && o.programArgs[0] == "--" {
					o.programArgs = o.programArgs[1:]
				}
				break
			}
			continue
		}
		name, value, hasValue := strings.Cut(strings.TrimLeft(word, "-"), "=")
		if nativebuild.ValidOptimization(name) && !hasValue {
			name, value, hasValue = "optimization", name, true
		}
		f := o.flags.Lookup(name)
		if f == nil {
			return nil, fmt.Errorf("unknown option %s", word)
		}
		if !hasValue {
			if b, ok := f.Value.(interface{ IsBoolFlag() bool }); ok && b.IsBoolFlag() {
				value = "true"
			} else {
				i++
				if i == len(args) {
					return nil, fmt.Errorf("-%s requires a value", name)
				}
				value = args[i]
			}
		}
		if err := o.flags.Set(name, value); err != nil {
			return nil, fmt.Errorf("-%s: %w", name, err)
		}
		o.set[name] = true
	}
	if command == "run" && len(inputs) > 1 {
		o.programArgs = append(inputs[1:], o.programArgs...)
		inputs = inputs[:1]
	}
	if len(inputs) > 1 {
		return nil, fmt.Errorf("select one project directory or .vbp file")
	}
	o.input = "."
	if len(inputs) == 1 {
		o.input = inputs[0]
	}
	if strings.HasSuffix(filepath.ToSlash(o.input), "/...") || o.input == "..." {
		return nil, fmt.Errorf("recursive ./... project selection is not supported yet")
	}
	if o.help {
		return o, nil
	}
	if err := o.loadConfig(); err != nil {
		return nil, err
	}
	if !nativebuild.ValidOptimization(o.optimization) {
		return nil, fmt.Errorf("invalid optimization level %q", o.optimization)
	}
	switch o.buildmode {
	case "", "exe", "dll", "xll", "ocx":
	default:
		return nil, fmt.Errorf("unknown build mode %q", o.buildmode)
	}
	if o.ir && o.semanticIR {
		return nil, fmt.Errorf("-ir and -semantic-ir are mutually exclusive")
	}
	if command != "build" && (o.ir || o.semanticIR) {
		return nil, fmt.Errorf("-%s is a build output option", map[bool]string{true: "ir", false: "semantic-ir"}[o.ir])
	}
	if command == "test" {
		if _, err := regexp.Compile(o.runPattern); err != nil {
			return nil, fmt.Errorf("-run: %w", err)
		}
		if o.timeout <= 0 {
			return nil, fmt.Errorf("timeout must be positive")
		}
		if o.lifecycle != "strict" && o.lifecycle != "rubberduck" {
			return nil, fmt.Errorf("lifecycle must be strict or rubberduck")
		}
	}
	return o, nil
}

func (o *options) loadOptions() project.LoadOptions {
	load := project.LoadOptions{ConditionalCompilation: *o.conditional, ConversionLocale: *o.locale,
		SourceEncoding: o.encoding, FixturePaths: *o.fixtures, ReferencePaths: o.references}
	if strings.EqualFold(filepath.Ext(o.input), ".vbp") {
		load.ProjectFile = o.input
	} else {
		load.Root = o.input
	}
	return load
}

func (o *options) lowerOptions() lowering.Options {
	return lowering.Options{Compatibility: *o.compatibility, COMEventExports: o.eventExports,
		UncheckedFloating: o.uncheckedFloating, NoDebugPrint: o.noDebugPrint}
}

func (o *options) warnUnused(stderr io.Writer, names ...string) {
	for _, name := range names {
		if o.set[name] {
			fmt.Fprintf(stderr, "warning: -%s is unused for the selected compilation stage\n", name)
		}
	}
}
