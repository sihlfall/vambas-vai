// Package classes embeds the VB declarations of native runtime libraries.
package classes

import (
	"embed"
	"path"
	"strings"
)

//go:embed */*.cls shared/*.vb
var files embed.FS

const sharedMarker = "' VambasShared "

// Names returns the class files as "Library/Class.cls" in a fixed order.
func Names() []string {
	var names []string
	libraries, err := files.ReadDir(".")
	if err != nil {
		panic(err) // The embedded files are fixed at build time.
	}
	for _, library := range libraries {
		entries, err := files.ReadDir(library.Name())
		if err != nil {
			panic(err)
		}
		for _, entry := range entries {
			if strings.HasSuffix(entry.Name(), ".cls") {
				names = append(names, library.Name()+"/"+entry.Name())
			}
		}
	}
	return names
}

// Source returns the text of a class. Each line "' VambasShared A B" stands for
// the members in shared/A.vb and shared/B.vb, which many controls have in common.
// VambasSelf in those files is the type of the class.
func Source(name string) string {
	var out strings.Builder
	self := path.Dir(name) + "." + strings.TrimSuffix(path.Base(name), ".cls")
	for _, line := range strings.SplitAfter(read(name), "\n") {
		shared, ok := strings.CutPrefix(line, sharedMarker)
		if !ok {
			out.WriteString(line)
			continue
		}
		for _, fragment := range strings.Fields(shared) {
			out.WriteString(strings.ReplaceAll(read("shared/"+fragment+".vb"), "VambasSelf", self))
		}
	}
	return out.String()
}

func read(name string) string {
	data, err := files.ReadFile(name)
	if err != nil {
		panic(err)
	}
	return string(data)
}
