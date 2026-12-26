// Package collation holds the CLDR text comparison data and its Go reference
// implementation. The C runtime tables are generated from the same Table.
package collation

import (
	_ "embed"
	"encoding/json"
	"fmt"
	"slices"
	"strconv"
	"strings"
	"sync"

	"golang.org/x/text/unicode/norm"
	"sihlfall.ch/vambas-vai/internal/vbalocale/localedata"
)

//go:embed cldr-49.json
var sourceJSON []byte

// Source is the distilled CLDR subset written by import_collation.py.
type Source struct {
	SchemaVersion int                     `json:"schemaVersion"`
	Kind          string                  `json:"kind"`
	Release       localedata.Release      `json:"release"`
	Files         []localedata.SourceFile `json:"files"`
	Repertoire    []struct {
		Low, High, Description string
	} `json:"repertoire"`
	Languages  map[string]string   `json:"languages"`
	Tailorings map[string][]string `json:"tailorings"`
	Entries    []string            `json:"entries"`
}

// Element is one collation element. Primaries are doubled ranks, which leaves
// a gap for a tailored letter on either side of each root primary. Secondaries
// are ranks; zero means ignorable at that level.
type Element struct {
	Primary             uint16
	Secondary, Tertiary uint8
}

// Span selects consecutive items of a shared pool.
type Span struct {
	First uint16
	Count uint8
}

// Char gives a character without canonical decomposition its elements.
type Char struct {
	Code     uint16
	Class    uint8 // Canonical combining class.
	Elements Span
}

// Decomposition is a full canonical decomposition into Table.Units.
type Decomposition struct {
	Code  uint16
	Units Span
}

// Pair is a contraction of two characters.
type Pair struct {
	First, Second uint16
	Elements      Span
}

// Tailoring is a collation over the shared table. Chars overrides root
// characters; Pairs is the complete contraction list. Backwards compares the
// secondary level from the end of the text.
type Tailoring struct {
	Name      string
	Backwards bool
	Chars     []Char
	Pairs     []Pair
}

// Table is the complete shared data. All lists are sorted by code.
type Table struct {
	Chars          []Char
	Decompositions []Decomposition
	Units          []uint16
	Elements       []Element
	Tailorings     []Tailoring       // Root first.
	Languages      map[string]string // Collation locale to tailoring name.
}

type weights [3]int // Raw CLDR levels.

type builder struct {
	table       Table
	vba         bool
	raw         map[string][]weights
	primaries   []int
	secondaries []int
	spans       map[string]Span
}

func parseSource() (*Source, error) {
	var source Source
	if err := json.Unmarshal(sourceJSON, &source); err != nil {
		return nil, err
	}
	if source.SchemaVersion != 1 || source.Kind != "cldr-collation-source" {
		return nil, fmt.Errorf("unsupported collation source %q version %d", source.Kind, source.SchemaVersion)
	}
	return &source, nil
}

// Build derives the table, either with the reviewed deviations for VBA's Text
// mode or as plain CLDR, which exists to check CLDR's own conformance data.
func Build(vba bool) (*Table, error) {
	source, err := parseSource()
	if err != nil {
		return nil, err
	}
	b := &builder{vba: vba, raw: map[string][]weights{}, spans: map[string]Span{}}
	b.table.Languages = map[string]string{"root": "root", "en-US": "root"}
	for language, name := range source.Languages {
		b.table.Languages[language] = name
	}
	if err := b.parseEntries(source.Entries); err != nil {
		return nil, err
	}
	if vba {
		if err := b.deviate(); err != nil {
			return nil, err
		}
	}
	if err := b.rankLevels(); err != nil {
		return nil, err
	}
	if err := b.addCharacters(); err != nil {
		return nil, err
	}
	root := Tailoring{Name: "root"}
	for text := range b.raw {
		if runes := []rune(text); len(runes) == 2 {
			elements, err := b.elements(b.raw[text])
			if err != nil {
				return nil, err
			}
			root.Pairs = append(root.Pairs, Pair{uint16(runes[0]), uint16(runes[1]), elements})
		}
	}
	sortPairs(root.Pairs)
	b.table.Tailorings = []Tailoring{root}
	for name, rules := range source.Tailorings {
		tailoring, err := b.tailor(name, rules, root)
		if err != nil {
			return nil, fmt.Errorf("%s: %w", name, err)
		}
		b.table.Tailorings = append(b.table.Tailorings, tailoring)
	}
	// CLDR's fr-CA is root with accents compared from the end. VBA orders accents
	// this way in fr-FR, which therefore selects it.
	b.table.Tailorings = append(b.table.Tailorings, Tailoring{Name: "fr_CA", Backwards: true, Pairs: root.Pairs})
	b.table.Languages["fr-CA"] = "fr_CA"
	slices.SortFunc(b.table.Tailorings[1:], func(a, b Tailoring) int { return strings.Compare(a.Name, b.Name) })
	return &b.table, nil
}

func (b *builder) parseEntries(entries []string) error {
	for _, entry := range entries {
		codes, text, ok := strings.Cut(entry, ";")
		if !ok {
			return fmt.Errorf("invalid entry %q", entry)
		}
		var key []rune
		for _, code := range strings.Fields(codes) {
			value, err := strconv.ParseUint(code, 16, 16)
			if err != nil {
				return err
			}
			key = append(key, rune(value))
		}
		if len(key) > 2 {
			return fmt.Errorf("unsupported contraction length: %q", entry)
		}
		var list []weights
		for _, element := range strings.Fields(text) {
			var w weights
			parts := strings.Split(element, ".")
			if len(parts) != 3 {
				return fmt.Errorf("invalid element in %q", entry)
			}
			for i, part := range parts {
				value, err := strconv.ParseUint(part, 16, 32)
				if err != nil {
					return err
				}
				w[i] = int(value)
			}
			if w == (weights{}) {
				continue
			}
			list = append(list, w)
		}
		b.raw[string(key)] = list
	}
	return nil
}

func (b *builder) rankLevels() error {
	primaries, secondaries := map[int]bool{}, map[int]bool{}
	for _, list := range b.raw {
		for _, w := range list {
			primaries[w[0]], secondaries[w[1]] = true, true
		}
	}
	rank := func(set map[int]bool) []int {
		var values []int
		for value := range set {
			if value != 0 {
				values = append(values, value)
			}
		}
		slices.Sort(values)
		return values
	}
	b.primaries, b.secondaries = rank(primaries), rank(secondaries)
	if len(b.primaries)*2+1 > 0xFFFF || len(b.secondaries) > 0xFF {
		return fmt.Errorf("collation ranks exceed the table layout")
	}
	return nil
}

func class(r rune) uint8 { return norm.NFD.PropertiesString(string(r)).CCC() }

func (b *builder) rank(w weights) (Element, error) {
	e := Element{Tertiary: uint8(w[2])}
	if w[2] > 0xFF {
		return e, fmt.Errorf("tertiary weight %X exceeds the table layout", w[2])
	}
	if w[0] != 0 {
		i, _ := slices.BinarySearch(b.primaries, w[0])
		e.Primary = uint16(i+1) * 2
	}
	if w[1] != 0 {
		i, _ := slices.BinarySearch(b.secondaries, w[1])
		e.Secondary = uint8(i + 1)
	}
	return e, nil
}

func (b *builder) elements(list []weights) (Span, error) {
	elements := make([]Element, len(list))
	for i, w := range list {
		var err error
		if elements[i], err = b.rank(w); err != nil {
			return Span{}, err
		}
	}
	return b.intern(elements)
}

func (b *builder) intern(elements []Element) (Span, error) {
	key := fmt.Sprint(elements)
	if span, ok := b.spans[key]; ok {
		return span, nil
	}
	if len(b.table.Elements)+len(elements) > 0xFFFF || len(elements) > 0xFF {
		return Span{}, fmt.Errorf("element pool exceeds the table layout")
	}
	span := Span{uint16(len(b.table.Elements)), uint8(len(elements))}
	b.table.Elements = append(b.table.Elements, elements...)
	b.spans[key] = span
	return span, nil
}

func (b *builder) addCharacters() error {
	var codes []rune
	for text := range b.raw {
		if runes := []rune(text); len(runes) == 1 {
			codes = append(codes, runes[0])
		}
	}
	slices.Sort(codes)
	for _, r := range codes {
		if nfd := []rune(norm.NFD.String(string(r))); (len(nfd) != 1 || nfd[0] != r) && !(b.vba && voicedKana(nfd)) {
			span := Span{uint16(len(b.table.Units)), uint8(len(nfd))}
			for _, part := range nfd {
				if _, ok := b.raw[string(part)]; !ok {
					return fmt.Errorf("U+%04X decomposes outside the repertoire", r)
				}
				b.table.Units = append(b.table.Units, uint16(part))
			}
			b.table.Decompositions = append(b.table.Decompositions, Decomposition{uint16(r), span})
			continue
		}
		span, err := b.elements(b.raw[string(r)])
		if err != nil {
			return err
		}
		b.table.Chars = append(b.table.Chars, Char{uint16(r), class(r), span})
	}
	return nil
}

func sortPairs(pairs []Pair) {
	slices.SortFunc(pairs, func(a, b Pair) int {
		return (int(a.First)<<16 | int(a.Second)) - (int(b.First)<<16 | int(b.Second))
	})
}

// tailor supports the rule forms the pinned tailorings use: a reset to one
// letter, optionally before it, followed by one new letter and its uppercase,
// or by only a case variant of the reset letter itself.
func (b *builder) tailor(name string, rules []string, root Tailoring) (Tailoring, error) {
	result := Tailoring{Name: name, Pairs: slices.Clone(root.Pairs)}
	assign := func(text string, span Span) error {
		switch runes := []rune(norm.NFD.String(text)); len(runes) {
		case 1:
			result.Chars = append(result.Chars, Char{uint16(runes[0]), class(runes[0]), span})
		case 2:
			result.Pairs = append(result.Pairs, Pair{uint16(runes[0]), uint16(runes[1]), span})
		default:
			return fmt.Errorf("unsupported tailored text %q", text)
		}
		return nil
	}
	used := map[uint16]bool{}
	for _, rule := range rules {
		if !b.supportedRule(rule) {
			continue
		}
		body, ok := strings.CutPrefix(rule, "&")
		body, before := strings.CutPrefix(body, "[before 1]")
		head, upper, hasCase := strings.Cut(body, "<<<")
		anchor, letter, isLetter := strings.Cut(head, "<")
		base := b.raw[anchor]
		if !ok || !hasCase || strings.ContainsAny(anchor+letter+upper, "<&[]=/| ") || len(base) != 1 || before && !isLetter {
			return result, fmt.Errorf("unsupported rule %q", rule)
		}
		element, err := b.rank(base[0])
		if err != nil {
			return result, err
		}
		if isLetter {
			if before {
				element.Primary--
			} else {
				element.Primary++
			}
			if used[element.Primary] {
				return result, fmt.Errorf("rule %q needs a second letter in one gap", rule)
			}
			used[element.Primary] = true
			lower, err := b.rank(weights{base[0][0], base[0][1], base[0][2]})
			if err != nil {
				return result, err
			}
			lower.Primary = element.Primary
			element = lower
			span, err := b.intern([]Element{element})
			if err != nil {
				return result, err
			}
			if err := assign(letter, span); err != nil {
				return result, err
			}
		}
		if !b.vba {
			element.Tertiary = 8
		}
		span, err := b.intern([]Element{element})
		if err != nil {
			return result, err
		}
		if err := assign(upper, span); err != nil {
			return result, err
		}
	}
	slices.SortFunc(result.Chars, func(a, b Char) int { return int(a.Code) - int(b.Code) })
	sortPairs(result.Pairs)
	return result, nil
}

var shared = sync.OnceValues(func() (*Table, error) { return Build(true) })

// Shared returns the VBA table used by the compiler and the runtime.
func Shared() (*Table, error) { return shared() }
