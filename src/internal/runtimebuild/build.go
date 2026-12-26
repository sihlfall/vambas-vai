package runtimebuild

import (
	"context"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
)

// Output returns the static archive runtime/Makefile builds for variant.
func Output(directory, variant string) string {
	return filepath.Join(directory, "build", variant, "libvambas_rt.a")
}

// Build brings one runtime/Makefile variant up to date and returns the
// absolute path of its output. make skips work that is already current.
func Build(ctx context.Context, directory, variant string) (string, error) {
	directory, err := filepath.Abs(directory)
	if err != nil {
		return "", err
	}
	if _, err := Make(ctx, directory, variant); err != nil {
		return "", err
	}
	return Output(directory, variant), nil
}

// Make runs runtime/Makefile targets and returns make's combined output.
// Concurrent callers, including other processes, are serialized on a lock
// file because two makes must not write the same build directory at once.
func Make(ctx context.Context, directory string, targets ...string) ([]byte, error) {
	makeTool, err := exec.LookPath("make")
	if err != nil {
		return nil, fmt.Errorf("runtime build: %w", err)
	}
	build := filepath.Join(directory, "build")
	if err := os.MkdirAll(build, 0o755); err != nil {
		return nil, fmt.Errorf("runtime build: %w", err)
	}
	lock, err := os.OpenFile(filepath.Join(build, ".lock"), os.O_CREATE|os.O_RDWR, 0o644)
	if err != nil {
		return nil, fmt.Errorf("runtime build: %w", err)
	}
	defer lock.Close() // Closing releases the lock.
	if err := lockFile(lock); err != nil {
		return nil, fmt.Errorf("runtime build lock: %w", err)
	}
	args := append([]string{"-C", directory, "--no-print-directory", "-s", "-j" + strconv.Itoa(runtime.NumCPU())}, targets...)
	output, err := exec.CommandContext(ctx, makeTool, args...).CombinedOutput()
	if err != nil {
		return output, fmt.Errorf("make %s: %w\n%s", strings.Join(targets, " "), err, output)
	}
	return output, nil
}
