// vambas-typelib extracts an SDK type library into a portable compiler reference.
package main

import (
	"encoding/json"
	"fmt"
	"os"
	"sihlfall.ch/vambas-vai/typelib"
)

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: vambas-typelib library.tlb (or .dll/.ocx)")
		os.Exit(2)
	}
	l, err := typelib.Load(os.Args[1])
	if err == nil {
		e := json.NewEncoder(os.Stdout)
		e.SetIndent("", "  ")
		err = e.Encode(l)
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}
