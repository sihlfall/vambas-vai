// Package identifiers centralizes the minimal VBA identifier policy. Only ASCII
// letters fold; admitted non-ASCII characters retain their exact spelling.
package identifiers

import (
	"strings"
	"unicode"
)

// Fold returns a lookup key, changing only ASCII A-Z to a-z. In particular it
// performs no Unicode case folding, normalization, expansion, or best-fit mapping.
// Type characters and bracket syntax are handled by callers, not by this policy.
func Fold(name string) string {
	for i := 0; i < len(name); i++ {
		if name[i] >= 'A' && name[i] <= 'Z' {
			key := []byte(name)
			for j := i; j < len(key); j++ {
				if key[j] >= 'A' && key[j] <= 'Z' {
					key[j] += 'a' - 'A'
				}
			}
			return string(key)
		}
	}
	return name
}

func Equal(a, b string) bool { return Fold(a) == Fold(b) }

// IsStart and IsContinue implement the optional non-Latin forms explicitly
// admitted by MS-VBAL 3.3.5.1. Type characters are separate lexical syntax.
func IsStart(r rune) bool {
	return r >= 'A' && r <= 'Z' || r >= 'a' && r <= 'z' ||
		r >= 0x80 && nonASCIIStart.contains(r)
}

func IsContinue(r rune) bool {
	return IsStart(r) || r >= '0' && r <= '9' || r == '_' ||
		r >= 0x80 && nonASCIIContinue.contains(r)
}

// IsWhitespace is WSC in MS-VBAL 3.2.2, not Unicode's broader IsSpace.
// CP2 characters (notably NBSP) belong to names, even if classified as Zs.
func IsWhitespace(r rune) bool {
	return r == '\t' || r == '\x19' || r == ' ' || r == '\u3000' ||
		unicode.Is(unicode.Zs, r) && !cp2.contains(r)
}

func IsLineBreak(r rune) bool {
	return r == '\r' || r == '\n' || r == '\u2028' || r == '\u2029'
}

func TrimWhitespace(text string) string { return strings.TrimFunc(text, IsWhitespace) }

// The admitted code-page repertoire is BMP-only. Deduplicating 256-bit pages
// keeps its sparse character table small without a runtime decoder or dependency.
type characterSet struct{ pages, bits string }

func (s characterSet) contains(r rune) bool {
	return r >= 0 && r <= 0xffff &&
		s.bits[int(s.pages[r>>8])*32+int(r&255)/8]&(1<<uint(r&7)) != 0
}
