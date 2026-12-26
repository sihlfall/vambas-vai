package collation

import (
	"fmt"
	"slices"
	"unicode"
)

// FoldVersion pins the Unicode data behind the generated folding table.
const FoldVersion = "15.0.0"

// FoldRange maps every step-th code point of an inclusive range by a delta.
type FoldRange struct {
	Low, High, Step rune
	Delta           int32
}

// Fold is Unicode simple case folding: the C and S mappings of CaseFolding.txt.
// It is one-to-one, has no Turkic mappings and never changes the UTF-16 length.
func Fold(r rune) rune {
	next := unicode.SimpleFold(r)
	if next == r {
		return r
	}
	// Cherokee folds to its original uppercase block; other scripts to lowercase.
	if r >= 0x13A0 && r <= 0x13FF || next >= 0x13A0 && next <= 0x13FF {
		return min(r, next)
	}
	return unicode.ToLower(unicode.ToUpper(r))
}

// Lower maps an uppercase character to its lowercase partner if the two simple
// mappings are inverse. ẞ, ς, ſ, İ, ı, titlecase digraphs and the letterlike
// K, Å and Ω signs therefore stay unchanged, as in VBA's LCase. So do pairs newer
// than Unicode 5.1. See the audits in llvm/audits/text-comparison.
func Lower(r rune) rune {
	if newerPair(r) {
		return r
	}
	if lower := unicode.ToLower(r); unicode.ToUpper(lower) == r {
		return lower
	}
	return r
}

// Upper is the inverse of Lower: it changes a character only if Lower maps the
// result back to it.
func Upper(r rune) rune {
	if upper := unicode.ToUpper(r); upper != r && Lower(upper) == r {
		return upper
	}
	return r
}

// newerPairs covers the cased characters that Unicode added after version 5.1, up
// to FoldVersion. Every measured pair from these ranges is unmatched in VBA, and
// every measured older one matches. Some ranges include uncased characters.
var newerPairs = [][2]rune{
	{0x037F, 0x037F}, {0x0524, 0x052F}, {0x10C7, 0x10CD}, {0x10FD, 0x10FF}, {0x13A0, 0x13FD},
	{0x1C80, 0x1CBF}, {0x2C70, 0x2C70}, {0x2C7E, 0x2C7F}, {0x2CEB, 0x2CF3}, {0x2D27, 0x2D2D},
	{0xA660, 0xA661}, {0xA698, 0xA69B}, {0xA78D, 0xA78D}, {0xA790, 0xA7F6}, {0xAB53, 0xABBF},
	{0x104B0, 0x1E943},
}

func newerPair(r rune) bool {
	return slices.ContainsFunc(newerPairs, func(block [2]rune) bool { return r >= block[0] && r <= block[1] })
}

// FoldRanges compresses Fold for the generated C table.
func FoldRanges() ([]FoldRange, error) { return ranges(Fold) }

// LowerRanges compresses Lower for the generated C table.
func LowerRanges() ([]FoldRange, error) { return ranges(Lower) }

// UpperRanges compresses Upper for the generated C table.
func UpperRanges() ([]FoldRange, error) { return ranges(Upper) }

func ranges(mapping func(rune) rune) ([]FoldRange, error) {
	if unicode.Version != FoldVersion {
		return nil, fmt.Errorf("Unicode %s folding data; expected %s: review the change and update FoldVersion", unicode.Version, FoldVersion)
	}
	var ranges []FoldRange
	for r := rune(0); r <= unicode.MaxRune; r++ {
		delta := int32(mapping(r) - r)
		if delta == 0 {
			continue
		}
		if len(ranges) != 0 {
			last := &ranges[len(ranges)-1]
			gap := r - last.High
			if delta == last.Delta && gap <= 2 && (last.Low == last.High || gap == last.Step) {
				last.Step, last.High = gap, r
				continue
			}
		}
		ranges = append(ranges, FoldRange{r, r, 1, delta})
	}
	return ranges, nil
}
