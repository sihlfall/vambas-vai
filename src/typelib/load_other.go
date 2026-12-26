//go:build !windows

package typelib

import "fmt"

func loadNative(path string) (Library, error) {
	return Library{}, fmt.Errorf("%s: native type-library extraction requires Windows; use a JSON snapshot from vambas-typelib", path)
}

func loadRegistered(identity LibraryIdentity) (Library, error) {
	return Library{}, fmt.Errorf("%s: the Windows type library registry is unavailable", identity.GUID)
}
