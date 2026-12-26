package ir

import (
	"fmt"
	"strings"
)

// ExternalEntryName is the DLL export spelling: the Alias, or else the
// unqualified declaration name.
func ExternalEntryName(x ExternalProcedure) string {
	if x.Alias != "" {
		return x.Alias
	}
	return x.Name[strings.LastIndex(x.Name, ".")+1:]
}

func validExternalSpecialization(program *Program, x ExternalProcedure) bool {
	if x.AnyOrigin == 0 {
		return len(x.AnyBindings) == 0
	}
	if x.AnyOrigin >= x.ID || int(x.AnyOrigin) > len(program.Externals) {
		return false
	}
	origin := program.Externals[x.AnyOrigin-1]
	if origin.AnyOrigin != 0 || len(x.AnyBindings) == 0 {
		return false
	}
	expected, ok := ExternalCallSignature(origin, x.AnyBindings, program.Records)
	if !ok || x.Name != fmt.Sprintf("%s$any%d", origin.Name, x.ID) || x.Alias != ExternalEntryName(origin) || x.Library != origin.Library || x.Class != origin.Class || x.Public != origin.Public || x.PtrSafe != origin.PtrSafe || x.IsSub != origin.IsSub || x.ReturnType != origin.ReturnType || x.Source != origin.Source || len(x.Parameters) != len(expected.Parameters) {
		return false
	}
	for i, p := range x.Parameters {
		if p != expected.Parameters[i] {
			return false
		}
	}
	return true
}
