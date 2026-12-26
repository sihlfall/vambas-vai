// Package nativebuild owns target selection and native object/link operations.
package nativebuild

import (
	"fmt"
	"runtime"
)

type Target struct {
	Name            string
	Triple          string
	OS              string
	Arch            string
	PointerBits     int
	RuntimePlatform string
}

var targets = []Target{
	{"linux/amd64", "x86_64-unknown-linux-gnu", "linux", "amd64", 64, "host"},
	{"linux/386", "i686-unknown-linux-gnu", "linux", "386", 32, "linux32"},
	{"windows/amd64", "x86_64-w64-windows-gnu", "windows", "amd64", 64, "mingw"},
	{"windows/386", "i686-w64-windows-gnu", "windows", "386", 32, "mingw32"},
	{"wasi/wasm32", "wasm32-wasi", "wasi", "wasm32", 32, "wasi"},
}

func Targets() []Target { return append([]Target(nil), targets...) }

func ResolveTarget(name string, pointerBits int) (Target, error) {
	if name == "" {
		arch := runtime.GOARCH
		if pointerBits == 32 && (arch == "amd64" || arch == "386") {
			arch = "386"
		}
		name = runtime.GOOS + "/" + arch
	}
	switch name {
	case "x86_64-pc-linux-gnu":
		name = "linux/amd64"
	case "i386-unknown-linux-gnu", "i686-pc-linux-gnu":
		name = "linux/386"
	case "wasm32-unknown-wasi", "wasm32-wasip1", "wasm32-unknown-wasip1", "wasip1/wasm":
		name = "wasi/wasm32"
	}
	for _, target := range targets {
		if name != target.Name && name != target.Triple {
			continue
		}
		if pointerBits != 0 && pointerBits != target.PointerBits {
			return Target{}, fmt.Errorf("target %s conflicts with the %d-bit source profile", name, pointerBits)
		}
		return target, nil
	}
	return Target{}, fmt.Errorf("unsupported target %q; see vbvai help targets", name)
}

func (t Target) Runnable() bool {
	return t.OS == runtime.GOOS && (t.Arch == runtime.GOARCH || t.Arch == "386" && runtime.GOARCH == "amd64")
}

func (t Target) ExecutableSuffix() string {
	if t.OS == "windows" {
		return ".exe"
	}
	if t.OS == "wasi" {
		return ".wasm"
	}
	return ""
}
