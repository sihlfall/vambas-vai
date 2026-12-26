//go:build windows && !amd64

package typelib

import "fmt"

func loadNative(path string) (Library, error) {
	return Library{}, fmt.Errorf("%s: native reference extraction currently requires Windows x64", path)
}

func loadRegistered(identity LibraryIdentity) (Library, error) {
	return Library{}, fmt.Errorf("%s: registered type library extraction currently requires Windows x64", identity.GUID)
}
