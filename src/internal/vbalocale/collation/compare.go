package collation

import (
	"cmp"
	"slices"
	"unicode/utf16"
)

// maxSegment bounds canonical reordering: one starter and its marks. Longer
// mark sequences continue in a new segment. The C runtime uses the same limit.
const maxSegment = 64

// Collation compares UTF-16 text under one tailoring. The zero Collation is
// the iso comparison: simple case folding and UTF-16 code-unit order.
type Collation struct {
	table     *Table
	tailoring *Tailoring
}

// Find resolves an exact collationLocale. Locales without imported data fail.
func (t *Table) Find(locale string) (Collation, bool) {
	name, ok := t.Languages[locale]
	if !ok {
		return Collation{}, false
	}
	i := slices.IndexFunc(t.Tailorings, func(t Tailoring) bool { return t.Name == name })
	return Collation{t, &t.Tailorings[i]}, true
}

func decode(text []uint16, at int) (rune, int) {
	r := rune(text[at])
	if utf16.IsSurrogate(r) && at+1 < len(text) {
		if pair := utf16.DecodeRune(r, rune(text[at+1])); pair != 0xFFFD {
			return pair, 2
		}
	}
	return r, 1 // Unpaired surrogates remain themselves.
}

// Compare returns -1, 0 or 1.
func (c Collation) Compare(left, right []uint16) int {
	if c.table == nil {
		return compareFolded(left, right)
	}
	// Even ignorable text differs from no text.
	if len(left) == 0 || len(right) == 0 {
		return cmp.Compare(min(len(left), 1), min(len(right), 1))
	}
	for level := 0; level < 3; level++ {
		if level == 1 && c.tailoring.Backwards {
			if order := c.compareBackwards(left, right); order != 0 {
				return order
			}
			continue
		}
		a, b := iterator{c: c, text: left}, iterator{c: c, text: right}
		for {
			x, y := a.weight(level), b.weight(level)
			if x < y {
				return -1
			}
			if x > y {
				return 1
			}
			if x == 0 {
				break
			}
		}
	}
	return 0
}

// compareBackwards compares secondary weights from the end: the last difference
// decides. Forward iteration over aligned ends needs no buffer in the C runtime.
func (c Collation) compareBackwards(left, right []uint16) int {
	a, b := iterator{c: c, text: left}, iterator{c: c, text: right}
	n, m := a.count(1), b.count(1)
	order := cmp.Compare(n, m)
	a, b = iterator{c: c, text: left}, iterator{c: c, text: right}
	for ; n > m; n-- {
		a.weight(1)
	}
	for ; m > n; m-- {
		b.weight(1)
	}
	for ; n > 0; n-- {
		if x, y := a.weight(1), b.weight(1); x != y {
			order = cmp.Compare(x, y)
		}
	}
	return order
}

func (it *iterator) count(level int) int {
	n := 0
	for it.weight(level) != 0 {
		n++
	}
	return n
}

// firstUnit keeps unpaired surrogates, which the utf16 encoders replace.
func firstUnit(r rune) rune {
	if r < 0x10000 {
		return r
	}
	high, _ := utf16.EncodeRune(r)
	return high
}

func compareFolded(left, right []uint16) int {
	i := 0
	for i < len(left) && i < len(right) {
		a, n := decode(left, i)
		b, _ := decode(right, i)
		if a, b = Fold(a), Fold(b); a != b {
			// Surrogate pairs sort below U+E000, as in Binary mode.
			if x, y := firstUnit(a), firstUnit(b); x != y {
				return cmp.Compare(x, y)
			}
			return cmp.Compare(a, b)
		}
		i += n
	}
	switch {
	case len(left) < len(right):
		return -1
	case len(left) > len(right):
		return 1
	}
	return 0
}

type item struct {
	code  rune
	class uint8
}

type iterator struct {
	c        Collation
	text     []uint16
	at       int
	segment  []item
	elements Span
	implicit rune // Nonzero for one pending character outside the table.
}

func findChar(chars []Char, r rune) (Char, bool) {
	i, ok := slices.BinarySearchFunc(chars, r, func(c Char, r rune) int { return int(c.Code) - int(r) })
	if !ok {
		return Char{}, false
	}
	return chars[i], true
}

func (it *iterator) class(r rune) uint8 {
	char, _ := findChar(it.c.table.Chars, r)
	return char.Class
}

// read returns the canonical decomposition of the character at the position.
func (it *iterator) read() ([]item, int) {
	r, n := decode(it.text, it.at)
	t := it.c.table
	i, ok := slices.BinarySearchFunc(t.Decompositions, r, func(d Decomposition, r rune) int { return int(d.Code) - int(r) })
	if !ok {
		return []item{{r, it.class(r)}}, n
	}
	units := t.Decompositions[i].Units
	var items []item
	for _, u := range t.Units[units.First:][:units.Count] {
		items = append(items, item{rune(u), it.class(rune(u))})
	}
	return items, n
}

func (it *iterator) fill() bool {
	if it.at >= len(it.text) {
		return false
	}
	items, n := it.read()
	it.segment = append(it.segment[:0], items...)
	it.at += n
	for it.at < len(it.text) {
		items, n = it.read()
		if items[0].class == 0 || len(it.segment)+len(items) > maxSegment {
			break
		}
		it.segment = append(it.segment, items...)
		it.at += n
	}
	// Canonical order: a stable sort of each run of marks.
	for i := 1; i < len(it.segment); i++ {
		for j := i; j > 0 && it.segment[j].class != 0 && it.segment[j-1].class > it.segment[j].class; j-- {
			it.segment[j-1], it.segment[j] = it.segment[j], it.segment[j-1]
		}
	}
	return true
}

func (it *iterator) pair(first, second rune) (Span, bool) {
	pairs := it.c.tailoring.Pairs
	i, ok := slices.BinarySearchFunc(pairs, second, func(p Pair, second rune) int {
		if p.First != uint16(first) || first > 0xFFFF {
			return int(p.First) - int(first)
		}
		return int(p.Second) - int(second)
	})
	if !ok {
		return Span{}, false
	}
	return pairs[i].Elements, true
}

// load maps the next character, or contraction, to its elements.
func (it *iterator) load() bool {
	if len(it.segment) == 0 && !it.fill() {
		return false
	}
	first := it.segment[0].code
	if len(it.segment) == 1 && it.at < len(it.text) {
		if next, n := it.read(); len(next) == 1 && next[0].class == 0 {
			if span, ok := it.pair(first, next[0].code); ok {
				it.segment, it.elements = it.segment[:0], span
				it.at += n
				return true
			}
		}
	}
	var blocked uint8
	for i, mark := range it.segment[1:] {
		if mark.class > blocked {
			if span, ok := it.pair(first, mark.code); ok {
				it.segment, it.elements = slices.Delete(it.segment, i+1, i+2)[1:], span
				return true
			}
		}
		blocked = mark.class
	}
	it.segment = it.segment[1:]
	char, ok := findChar(it.c.tailoring.Chars, first)
	if !ok {
		char, ok = findChar(it.c.table.Chars, first)
	}
	if ok {
		it.elements = char.Elements
	} else {
		it.implicit = first
		if first < 0x10000 {
			it.implicit = Lower(first) // VBA ignores case only in the BMP here.
		}
	}
	return true
}

// weight returns the next nonzero weight, or zero at the end of the text.
func (it *iterator) weight(level int) uint32 {
	for {
		for it.elements.Count != 0 {
			e := it.c.table.Elements[it.elements.First]
			it.elements.First++
			it.elements.Count--
			if w := [3]uint32{uint32(e.Primary), uint32(e.Secondary), uint32(e.Tertiary)}[level]; w != 0 {
				return w
			}
		}
		if it.implicit != 0 {
			// Characters without data follow the table in code-point order.
			w := [3]uint32{0x10000 + uint32(it.implicit), 1, 1}[level]
			it.implicit = 0
			return w
		}
		if !it.load() {
			return 0
		}
	}
}
