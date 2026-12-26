package llvm

import (
	"fmt"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ir"
)

func objectFixtureMetadata(p *ir.Program) string {
	if len(p.ObjectFixtures) == 0 {
		return ""
	}
	var out strings.Builder
	var entries []string
	for i, binding := range p.ObjectFixtures {
		units := utf16.Encode([]rune(binding.ProgID))
		var values []string
		for _, unit := range units {
			values = append(values, fmt.Sprintf("i16 %d", unit))
		}
		fmt.Fprintf(&out, "; object fixture %q => %s (%q)\n@vba.object.fixture.name%d = private constant [%d x i16] [%s]\n", binding.ProgID, p.Procedures[binding.Factory-1].Name, binding.Manifest, i, len(units), strings.Join(values, ","))
		entries = append(entries, fmt.Sprintf("{ptr,i32,ptr} {ptr @vba.object.fixture.name%d,i32 %d,ptr @vba.p%d}", i, len(units), binding.Factory))
	}
	fmt.Fprintf(&out, "@vba.object.fixtures = private constant [%d x {ptr,i32,ptr}] [%s]\n", len(entries), strings.Join(entries, ","))
	fmt.Fprintf(&out, "@vba.object.fixture.context = private constant {i32,ptr} {i32 %d,ptr @vba.object.fixtures}\n", len(entries))
	return out.String()
}
