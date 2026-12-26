// vbvai is the public compiler and language-tools driver.
package main

import (
	"context"
	"os"
	"os/signal"
	"syscall"

	"sihlfall.ch/vambas-vai/internal/vbvaicli"
)

func main() {
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	os.Exit(vbvaicli.Run(ctx, os.Args[1:], os.Stdin, os.Stdout, os.Stderr))
}
