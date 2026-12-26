package nativebuild

import (
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
)

// Binary distributions use one O2 runtime per target, independently of the
// application's optimization level. The manifest keeps them separate from
// development archives built with another CRT or compiler support library.
type bundleManifest struct {
	Version      int                      `json:"version"`
	Toolchain    string                   `json:"toolchain"`
	CRT          string                   `json:"crt"`
	Optimization string                   `json:"optimization"`
	Archives     map[string]bundleArchive `json:"archives"`
}

type bundleArchive struct {
	Path   string `json:"path"`
	SHA256 string `json:"sha256"`
}

func bundledArchive(options Options) (string, bool, error) {
	manifest := filepath.Join(options.RuntimeDir, "bundle.json")
	file, err := os.Open(manifest)
	if os.IsNotExist(err) {
		return "", false, nil
	}
	if err != nil {
		return "", true, err
	}
	defer file.Close()
	decoder := json.NewDecoder(file)
	decoder.DisallowUnknownFields()
	var bundle bundleManifest
	if err := decoder.Decode(&bundle); err != nil {
		return "", true, fmt.Errorf("runtime bundle: %w", err)
	}
	if err := decoder.Decode(new(any)); err != io.EOF {
		return "", true, fmt.Errorf("runtime bundle must contain one JSON object")
	}
	if bundle.Version != 1 || bundle.Toolchain == "" || bundle.CRT != "ucrt" || bundle.Optimization != "O2" {
		return "", true, fmt.Errorf("unsupported runtime bundle configuration in %s", manifest)
	}
	entry, ok := bundle.Archives[options.Target.Name]
	if !ok {
		return "", true, fmt.Errorf("runtime bundle has no archive for %s", options.Target.Name)
	}
	if !filepath.IsLocal(entry.Path) || strings.ContainsAny(entry.Path, `\:`) {
		return "", true, fmt.Errorf("invalid bundled runtime path %q", entry.Path)
	}
	toolchain := filepath.Join(options.RuntimeDir, "..", "toolchain", "bin")
	extension := ""
	if runtime.GOOS == "windows" {
		extension = ".exe"
	}
	compiler, err := exec.LookPath(options.Clang)
	if err != nil {
		return "", true, err
	}
	expected, err := os.Stat(filepath.Join(toolchain, "clang"+extension))
	if err != nil {
		return "", true, fmt.Errorf("bundled compiler: %w", err)
	}
	actual, err := os.Stat(compiler)
	if err != nil || !os.SameFile(expected, actual) {
		return "", true, fmt.Errorf("runtime bundle %s requires its accompanying Clang; use -runtime with matching sources for another toolchain", bundle.Toolchain)
	}
	if _, err := os.Stat(filepath.Join(toolchain, "ld.lld"+extension)); err != nil {
		return "", true, fmt.Errorf("bundled linker: %w", err)
	}
	archive := filepath.Join(options.RuntimeDir, filepath.FromSlash(entry.Path))
	data, err := os.Open(archive)
	if err != nil {
		return "", true, err
	}
	defer data.Close()
	hash := sha256.New()
	if _, err := io.Copy(hash, data); err != nil {
		return "", true, err
	}
	if hex.EncodeToString(hash.Sum(nil)) != entry.SHA256 {
		return "", true, fmt.Errorf("bundled runtime checksum mismatch: %s", archive)
	}
	return archive, true, nil
}
