package preprocessor

import (
	"unicode/utf16"

	"golang.org/x/text/unicode/norm"
)

type likeRange struct{ lo, hi uint16 }
type likeToken struct {
	kind    uint16
	char    uint16
	negated bool
	ranges  []likeRange
}

func (l *localeRules) compareUnit(a, b uint16) int {
	if a == b {
		return 0
	}
	if a >= 0xd800 && a <= 0xdfff || b >= 0xd800 && b <= 0xdfff {
		if a < b {
			return -1
		}
		return 1
	}
	return l.collator.CompareString(string(rune(a)), string(rune(b)))
}

func (l *localeRules) like(text, pattern string) (bool, error) {
	// Normalize canonical equivalents before matching, while ? and # operate
	// on VBA's UTF-16 code units. Work is polynomial and explicitly bounded.
	s := utf16.Encode([]rune(norm.NFC.String(text)))
	p := utf16.Encode([]rune(norm.NFC.String(pattern)))
	if int64(len(s)+1)*int64(len(p)+1) > 4_000_000 {
		return false, evalError(DiagnosticOverflow, "Like pattern exceeds the evaluation work limit")
	}
	var tokens []likeToken
	for i := 0; i < len(p); i++ {
		t := likeToken{kind: p[i]}
		switch p[i] {
		case '*', '?', '#':
		case '[':
			i++
			if i >= len(p) {
				return false, evalError(DiagnosticInvalidPattern, "Unterminated Like character list")
			}
			if p[i] == ']' {
				continue
			} // [] is the empty string.
			if p[i] == '!' {
				t.negated = true
				i++
			}
			start := i
			for i < len(p) && p[i] != ']' {
				i++
			}
			if i >= len(p) || i == start {
				return false, evalError(DiagnosticInvalidPattern, "Invalid Like character list")
			}
			for j := start; j < i; j++ {
				lo, hi := p[j], p[j]
				if j+2 < i && p[j+1] == '-' {
					hi = p[j+2]
					j += 2
					if l.compareUnit(lo, hi) > 0 {
						return false, evalError(DiagnosticInvalidPattern, "Descending Like character range")
					}
				}
				t.ranges = append(t.ranges, likeRange{lo, hi})
			}
		default:
			t.kind = 0
			t.char = p[i]
		}
		tokens = append(tokens, t)
	}
	previous := make([]bool, len(s)+1)
	previous[0] = true
	current := make([]bool, len(s)+1)
	for _, t := range tokens {
		clear(current)
		if t.kind == '*' {
			current[0] = previous[0]
		}
		for i, c := range s {
			if t.kind == '*' {
				current[i+1] = previous[i+1] || current[i]
				continue
			}
			if !previous[i] {
				continue
			}
			match := false
			switch t.kind {
			case '?':
				match = true
			case '#':
				match = c >= '0' && c <= '9'
			case '[':
				for _, r := range t.ranges {
					if l.compareUnit(r.lo, c) <= 0 && l.compareUnit(c, r.hi) <= 0 {
						match = true
						break
					}
				}
				if t.negated {
					match = !match
				}
			default:
				match = l.compareUnit(t.char, c) == 0
			}
			current[i+1] = match
		}
		previous, current = current, previous
	}
	return previous[len(s)], nil
}
