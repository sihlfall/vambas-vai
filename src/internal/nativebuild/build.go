package nativebuild

import (
	"context"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"

	"sihlfall.ch/vambas-vai/internal/runtimebuild"
)

type Options struct {
	Target       Target
	Clang        string
	RuntimeDir   string
	Optimization string
	Strip        bool
	BackendArgs  []string
	LinkerArgs   []string
	WorkDir      string
	Diagnostics  io.Writer
}

func ValidOptimization(level string) bool {
	switch level {
	case "O0", "O1", "O2", "O3", "Os", "Oz":
		return true
	}
	return false
}

// Build materializes the application's LLVM and object files before linking.
// A current prebuilt runtime archive is preferred. Development trees can also
// supply C sources to Clang's link driver; their temporary objects stay in WORK.
func Build(ctx context.Context, text, output string, options Options) error {
	if options.Clang == "" {
		options.Clang = Tool("clang")
	}
	if options.RuntimeDir == "" {
		options.RuntimeDir = DefaultRuntimeDir()
	}
	if options.Optimization == "" {
		options.Optimization = "O0"
	}
	if !ValidOptimization(options.Optimization) {
		return fmt.Errorf("invalid optimization level %q", options.Optimization)
	}
	if options.Diagnostics == nil {
		options.Diagnostics = io.Discard
	}
	if options.Target.Triple == "" {
		return fmt.Errorf("native build requires a resolved target")
	}
	input := filepath.Join(options.WorkDir, "program.ll")
	object := filepath.Join(options.WorkDir, "program.o")
	if err := os.WriteFile(input, []byte(text), 0600); err != nil {
		return err
	}
	archive, bundled, err := bundledArchive(options)
	if err != nil {
		return err
	}
	flags := targetFlags(options.Target, bundled)
	args := append([]string(nil), options.BackendArgs...)
	args = append(args, flags...)
	args = append(args, "-"+options.Optimization, "-c", input, "-o", object)
	if err := invoke(ctx, options, "object generation", args); err != nil {
		return err
	}
	args = append([]string(nil), flags...)
	args = append(args, "-"+options.Optimization, object)
	if !bundled {
		sources, err := runtimebuild.Sources(options.RuntimeDir)
		if err != nil {
			return err
		}
		archive = currentRuntimeArchive(options, sources)
		if archive == "" {
			args = append(args, "-std=c11", fmt.Sprintf("-DVBA_RUNTIME_POINTER_BITS=%d", options.Target.PointerBits))
			args = append(args, sources...)
		}
	}
	if archive != "" {
		args = append(args, archive)
	}
	args = append(args, linkFlags(options.Target, bundled)...)
	if bundled {
		compiler, _ := exec.LookPath(options.Clang)
		extension := filepath.Ext(compiler)
		args = append(args, "--ld-path="+filepath.Join(filepath.Dir(compiler), "ld.lld"+extension))
	}
	if options.Strip {
		args = append(args, "-Wl,--strip-all")
	}
	args = append(args, options.LinkerArgs...)
	args = append(args, "-o", output)
	return invoke(ctx, options, "native link", args)
}

func invoke(ctx context.Context, options Options, phase string, args []string) error {
	command := exec.CommandContext(ctx, options.Clang, args...)
	command.Env = append(os.Environ(), "TMPDIR="+options.WorkDir, "TMP="+options.WorkDir, "TEMP="+options.WorkDir)
	data, err := command.CombinedOutput()
	if len(data) != 0 {
		options.Diagnostics.Write(data)
	}
	if err != nil {
		return fmt.Errorf("%s: %w", phase, err)
	}
	return nil
}

func targetFlags(target Target, bundled bool) []string {
	flags := []string{"--target=" + target.Triple, "-ffunction-sections", "-fdata-sections"}
	if target.Arch == "386" {
		flags = append(flags, "-msse2", "-mfpmath=sse")
	}
	if target.OS == "windows" {
		flags = append(flags, "-D_WIN32_WINNT=0x0601", "-fno-stack-protector")
		if bundled {
			return flags
		}
		prefix := "VBA_WINDOWS"
		if target.Arch == "386" {
			prefix += "32"
		}
		if sysroot := os.Getenv(prefix + "_SYSROOT"); sysroot != "" {
			flags = append(flags, "--sysroot="+sysroot)
		}
		if gcc := os.Getenv(prefix + "_GCC_LIBDIR"); gcc != "" {
			flags = append(flags, "-B"+gcc)
		}
	} else if target.OS == "wasi" {
		if sysroot := os.Getenv("VBA_WASI_SYSROOT"); sysroot != "" {
			flags = append(flags, "--sysroot="+sysroot)
		}
	}
	return flags
}

func linkFlags(target Target, bundled bool) []string {
	var flags []string
	if !bundled && (target.OS == "windows" || target.Arch == "386" || target.OS == "wasi") {
		if path, err := exec.LookPath(Tool("ld.lld")); err == nil {
			flags = append(flags, "--ld-path="+path)
		}
	}
	switch target.OS {
	case "windows":
		prefix := "VBA_WINDOWS"
		if target.Arch == "386" {
			prefix += "32"
		}
		if gcc := os.Getenv(prefix + "_GCC_LIBDIR"); !bundled && gcc != "" {
			flags = append(flags, "-L"+gcc)
		}
		flags = append(flags, "-lole32", "-loleaut32", "-luuid", "-luser32", "-lgdi32")
		if bundled {
			flags = append(flags, "--rtlib=compiler-rt")
		} else if runtime.GOOS != "windows" {
			flags = append(flags, "-lmingwex", "-lmsvcrt", "-lkernel32", "-lgcc")
		}
		flags = append(flags, "-Wl,--gc-sections")
	case "linux":
		if target.Arch == "386" {
			flags = append(flags, "-rtlib=compiler-rt")
		}
		flags = append(flags, "-Wl,--gc-sections", "-lm")
	case "wasi":
		if directory := os.Getenv("VBA_WASI_BUILTINS_DIR"); directory != "" {
			flags = append(flags, "-nodefaultlibs", "-lc", filepath.Join(directory, "libclang_rt.builtins-wasm32.a"))
		}
		flags = append(flags, "-lm")
	}
	return flags
}

func currentRuntimeArchive(options Options, sources []string) string {
	platform := options.Target.RuntimePlatform
	if options.Target.OS == runtime.GOOS && options.Target.Arch == runtime.GOARCH {
		platform = "host"
	} else if platform == "host" {
		// A host archive from another operating system is not a cross runtime.
		return ""
	}
	archive := filepath.Join(options.RuntimeDir, "build", platform+"-"+options.Optimization, "libvambas_rt.a")
	info, err := os.Stat(archive)
	if err != nil || info.IsDir() {
		return ""
	}
	inputs := append(append([]string(nil), sources...),
		filepath.Join(options.RuntimeDir, "sources.txt"), filepath.Join(options.RuntimeDir, "Makefile"))
	headers, err := filepath.Glob(filepath.Join(options.RuntimeDir, "layer_*", "*.h"))
	if err != nil {
		return ""
	}
	inputs = append(inputs, headers...)
	for _, input := range inputs {
		stat, err := os.Stat(input)
		if err != nil || stat.ModTime().After(info.ModTime()) {
			return ""
		}
	}
	return archive
}
