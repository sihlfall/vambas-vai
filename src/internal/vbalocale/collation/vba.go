package collation

import (
	"fmt"
	"slices"
	"strings"
	"unicode"
)

// expansions are equal to their letters in VBA. CLDR keeps them distinct.
var expansions = map[string]string{
	"ß": "ss", "ẞ": "ss", "æ": "ae", "Æ": "ae", "œ": "oe", "Œ": "oe", "þ": "th", "Þ": "th",
}

// smallKana lists the CLDR tertiary weights of small hiragana, small katakana and
// small halfwidth katakana.
var smallKana = map[int]bool{0x0D: true, 0x0F: true, 0x10: true}

// voicedKana reports a letter that decomposes into a kana and a sound mark.
func voicedKana(nfd []rune) bool {
	return len(nfd) == 2 && (nfd[1] == 0x3099 || nfd[1] == 0x309A)
}

// deviate changes the CLDR weights to VBA's Text mode as measured in
// llvm/audits/text-comparison. Equality and the order of letters and digits
// follow VBA; the order of punctuation, symbols and controls stays CLDR's.
func (b *builder) deviate() error {
	// Case, width, kana type and compatibility variants have only a tertiary
	// difference in CLDR and none in VBA. Raw weights are spread to leave room for
	// new ones between them.
	const spread = 4
	var controls []rune
	for text, list := range b.raw {
		for i := range list {
			small := smallKana[list[i][2]]
			list[i] = weights{list[i][0] * spread, list[i][1] * spread, 0}
			if small {
				list[i][1]-- // A small kana sorts just before the full-size one.
			}
		}
		if r := []rune(text)[0]; len(list) == 0 && r != 0 && (unicode.IsControl(r) || r == 0x200B) {
			controls = append(controls, r)
		}
	}
	one := func(text string) (weights, error) {
		if list := b.raw[text]; len(list) == 1 {
			return list[0], nil
		}
		return weights{}, fmt.Errorf("%q needs exactly one element", text)
	}
	for text, letters := range expansions {
		var list []weights
		for _, r := range letters {
			w, err := one(string(r))
			if err != nil {
				return err
			}
			list = append(list, w)
		}
		b.raw[text] = list
	}
	// Controls and the zero-width space are ignorable in CLDR, but only NUL is in
	// VBA. They sort first, by code.
	slices.Sort(controls)
	for i, r := range controls {
		b.raw[string(r)] = []weights{{i + 1, 0x20 * spread, 0}}
	}
	for _, d := range []struct {
		text, base         string
		primary, secondary int
	}{
		{"\u00a0", " ", 1, 0},      // A no-break space differs from a space.
		{"µ", "μ", -1, 0},          // The micro sign sorts just before mu.
		{"ϴ", "θ", 0, 1},           // The theta symbol differs from theta.
		{"\u030a", "\u0303", 0, 1}, // A ring sorts after a diaeresis and a tilde.
		// Greek symbols sort just after their letters, but U+03F5 equals epsilon.
		{"ϐ", "β", 0, 1},
		{"ϑ", "θ", 0, 1},
		{"ϕ", "φ", 0, 1},
		{"ϖ", "π", 0, 1},
		{"ϰ", "κ", 0, 1},
		{"ϱ", "ρ", 0, 1},
		{"ϲ", "σ", 0, 1},
		{"Ϲ", "σ", 0, 1},
		// A separate sound mark sorts after the one within a letter such as が, which
		// addCharacters therefore keeps whole.
		{"\u3099", "\u3099", 0, 1},
		{"\u309a", "\u309a", 0, 1},
		{"\uff9e", "\uff9e", 0, 1},
		{"\uff9f", "\uff9f", 0, 1},
	} {
		w, err := one(d.base)
		if err != nil {
			return err
		}
		b.raw[d.text] = []weights{{w[0] + d.primary, w[1] + d.secondary, 0}}
	}
	// Dotless i is an i with a mark below every other one: i < ı < İ.
	i, err := one("i")
	if err != nil {
		return err
	}
	b.raw["ı"] = []weights{i, {0, 0x20*spread + 1, 0}}
	if err := b.separateNewerPairs(); err != nil {
		return err
	}
	// VBA has no contraction of l and a middle dot.
	for text := range b.raw {
		if runes := []rune(text); len(runes) == 2 && strings.ContainsRune("lL", runes[0]) {
			delete(b.raw, text)
		}
	}
	return nil
}

// separateNewerPairs places a letter that Unicode added after version 5.1 just
// before its older case partner. VBA does not know it, so the two differ.
func (b *builder) separateNewerPairs() error {
	for text := range b.raw {
		runes := []rune(text)
		if len(runes) != 1 || !newerPair(runes[0]) {
			continue
		}
		for partner := unicode.SimpleFold(runes[0]); partner != runes[0]; partner = unicode.SimpleFold(partner) {
			if newerPair(partner) {
				continue
			}
			list := slices.Clone(b.raw[string(partner)])
			if len(list) == 0 || list[0][0] == 0 {
				return fmt.Errorf("U+%04X has no weight for its case partner", partner)
			}
			list[0][0]--
			b.raw[text] = list
			break
		}
	}
	return nil
}

// supportedRule leaves out the Turkish rules for dotted and dotless i: VBA
// compares them alike under every measured LCID.
func (b *builder) supportedRule(rule string) bool {
	return !b.vba || !strings.ContainsAny(rule, "ıİ")
}
