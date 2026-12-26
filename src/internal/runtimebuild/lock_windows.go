//go:build windows

package runtimebuild

import (
	"os"
	"syscall"
	"unsafe"
)

var procLockFileEx = syscall.NewLazyDLL("kernel32.dll").NewProc("LockFileEx")

// lockFile blocks until this process holds an exclusive lock on file.
func lockFile(file *os.File) error {
	const lockfileExclusiveLock = 2
	var overlapped syscall.Overlapped
	r, _, err := procLockFileEx.Call(file.Fd(), lockfileExclusiveLock, 0, 1, 0,
		uintptr(unsafe.Pointer(&overlapped)))
	if r == 0 {
		return err
	}
	return nil
}
