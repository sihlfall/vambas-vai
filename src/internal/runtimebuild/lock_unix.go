//go:build unix

package runtimebuild

import (
	"os"
	"syscall"
)

// lockFile blocks until this process holds an exclusive lock on file.
func lockFile(file *os.File) error {
	for {
		err := syscall.Flock(int(file.Fd()), syscall.LOCK_EX)
		if err != syscall.EINTR {
			return err
		}
	}
}
