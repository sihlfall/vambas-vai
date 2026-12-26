// Package preprocessor selects VBA conditional-compilation branches before
// ordinary parsing. It has no dependency on binding, checking, or code generation.
package preprocessor

import (
	"fmt"
	"sort"
	"strconv"
	"strings"

	"golang.org/x/text/language"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
)

type Language uint8

const (
	VBA7 Language = iota // The zero value selects the modern language profile.
	VBA6
	VB6
)

type Platform uint8

const (
	Windows Platform = iota // Compatibility environment, independent of host OS.
	Mac
)

// Profile is a value describing the VBA environment being emulated. PointerBits
// is 32 or 64; zero uses the native toolchain's pointer width.
type Profile struct {
	Language    Language
	Platform    Platform
	PointerBits int
}

// ResolveProfile accepts an injectable native pointer width. Cross-compilers
// should supply the actual target width. Host OS intentionally has no influence.
func ResolveProfile(requested Profile, nativePointerBits int) (Profile, error) {
	if requested.PointerBits == 0 {
		requested.PointerBits = nativePointerBits
	}
	if requested.PointerBits != 32 && requested.PointerBits != 64 {
		return Profile{}, fmt.Errorf("unsupported pointer width %d (expected 32 or 64)", requested.PointerBits)
	}
	if requested.Language > VB6 || requested.Platform > Mac {
		return Profile{}, fmt.Errorf("unknown conditional compilation profile")
	}
	if requested.Language != VBA7 && requested.PointerBits == 64 {
		return Profile{}, fmt.Errorf("VBA6 and VB6 profiles require a 32-bit target")
	}
	return requested, nil
}

const DefaultMaxNesting = 128

// Options is input configuration. NewEnvironment copies Constants, and the
// returned environment can be shared by concurrent preprocessing operations.
type Options struct {
	Locale            string            // Empty selects iso, independently of the host locale.
	LocaleTables      []vbalocale.Table // Validated compile-in locale definitions.
	DateReferenceYear int               // Zero selects 2000 for yearless date strings/literals.
	Profile           Profile
	Constants         map[string]Value
	MaxNesting        int // Zero uses DefaultMaxNesting; the maximum is 1024.
}

type Environment struct {
	locale        vbalocale.Table
	collation     language.Tag
	referenceYear int
	profile       Profile
	constants     map[string]Value
	maxNesting    int
}

func NewEnvironment(options Options) (*Environment, error) {
	locale, collation, err := conditionalLocale(options.Locale, options.LocaleTables)
	if err != nil {
		return nil, err
	}
	year := options.DateReferenceYear
	if year == 0 {
		year = 2000
	}
	if year < 100 || year > 9999 {
		return nil, fmt.Errorf("date reference year must be between 100 and 9999")
	}
	profile, err := ResolveProfile(options.Profile, strconv.IntSize)
	if err != nil {
		return nil, err
	}
	limit := options.MaxNesting
	if limit == 0 {
		limit = DefaultMaxNesting
	}
	if limit < 1 || limit > 1024 {
		return nil, fmt.Errorf("conditional nesting limit must be between 1 and 1024")
	}
	e := &Environment{profile: profile, locale: locale, collation: collation, referenceYear: year, maxNesting: limit, constants: map[string]Value{
		"vba7":  BooleanValue(profile.Language == VBA7),
		"vba6":  BooleanValue(profile.Language != VB6),
		"win16": BooleanValue(false),
		"win32": BooleanValue(profile.Platform == Windows),
		"win64": BooleanValue(profile.Platform == Windows && profile.PointerBits == 64),
		"mac":   BooleanValue(profile.Platform == Mac),
	}}
	// Sort so invalid configuration produces the same error on every run.
	names := make([]string, 0, len(options.Constants))
	for name := range options.Constants {
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		key, ok := nameKey(name)
		if !ok {
			return nil, fmt.Errorf("invalid conditional constant name %q", name)
		}
		if isBuiltin(key) {
			return nil, fmt.Errorf("conditional constant %q is reserved", name)
		}
		if _, exists := e.constants[key]; exists {
			return nil, fmt.Errorf("duplicate conditional constant %q", name)
		}
		v := options.Constants[name]
		if !v.valid() {
			return nil, fmt.Errorf("invalid value for conditional constant %q", name)
		}
		if v.kind == LongLong && profile.PointerBits != 64 {
			return nil, fmt.Errorf("LongLong constant %q requires a 64-bit profile", name)
		}
		e.constants[key] = v
	}
	return e, nil
}

func (e *Environment) Profile() Profile { return e.profile }

// Constants returns a copy, including the reserved built-in constants.
func (e *Environment) Constants() map[string]Value {
	values := make(map[string]Value, len(e.constants))
	for name, value := range e.constants {
		values[name] = value
	}
	return values
}

func isBuiltin(key string) bool {
	switch key {
	case "vba6", "vba7", "win16", "win32", "win64", "mac":
		return true
	}
	return false
}

func nameKey(name string) (string, bool) {
	if len(name) > 0 && strings.ContainsRune("%&^!#@$", rune(name[len(name)-1])) {
		name = name[:len(name)-1]
	}
	for i, r := range name {
		if i == 0 && !identifiers.IsStart(r) || i != 0 && !identifiers.IsContinue(r) {
			return "", false
		}
	}
	return identifiers.Fold(name), name != ""
}
