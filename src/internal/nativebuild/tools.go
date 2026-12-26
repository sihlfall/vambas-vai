package nativebuild

import (
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
)

func Tool(name string) string {
	extension := ""
	if runtime.GOOS == "windows" {
		extension = ".exe"
	}
	executable, _ := os.Executable()
	directory := filepath.Dir(executable)
	for _, path := range []string{
		filepath.Join(directory, "..", "toolchain", "bin", name+extension),
		filepath.Join(directory, name+extension),
	} {
		if info, err := os.Stat(path); err == nil && !info.IsDir() {
			absolute, _ := filepath.Abs(path)
			return absolute
		}
	}
	for _, candidate := range []string{name + "-20", name} {
		if path, err := exec.LookPath(candidate); err == nil {
			return path
		}
	}
	return name + "-20"
}

func DefaultRuntimeDir() string {
	executable, _ := os.Executable()
	directory := filepath.Dir(executable)
	_, file, _, _ := runtime.Caller(0)
	for _, path := range []string{
		filepath.Join(directory, "..", "runtime"),
		filepath.Join(directory, "..", "src", "runtime"),
		filepath.Join(directory, "runtime"),
		filepath.Join(filepath.Dir(file), "..", "..", "runtime"),
	} {
		if info, err := os.Stat(filepath.Join(path, "bundle.json")); err == nil && !info.IsDir() {
			absolute, _ := filepath.Abs(path)
			return absolute
		}
		if info, err := os.Stat(filepath.Join(path, "sources.txt")); err == nil && !info.IsDir() {
			absolute, _ := filepath.Abs(path)
			return absolute
		}
	}
	return filepath.Join(directory, "..", "runtime")
}

// NewWork never reuses or removes the caller's parent directory.
func NewWork(parent string, keep bool, diagnostics io.Writer) (string, func(), error) {
	if parent != "" {
		absolute, err := filepath.Abs(parent)
		if err != nil {
			return "", nil, err
		}
		parent = absolute
		if err := os.MkdirAll(parent, 0755); err != nil {
			return "", nil, err
		}
	}
	directory, err := os.MkdirTemp(parent, "vbvai-*")
	if err != nil {
		return "", nil, err
	}
	if keep && diagnostics != nil {
		fmt.Fprintf(diagnostics, "WORK=%s\n", directory)
	}
	cleanup := func() {
		if !keep {
			os.RemoveAll(directory)
		}
	}
	return directory, cleanup, nil
}
