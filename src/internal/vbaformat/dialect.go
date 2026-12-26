// Package vbaformat owns Format-family compatibility rules shared by semantic
// consumers and runtime twins. Locale data and native target do not select them.
package vbaformat

// Dialect is static source-language configuration. Vba is the zero value,
// matching the automatic VBA7 source profile. Its provisional reference is
// Excel VBA x64; this does not establish VBA x86/VBA6/Mac host agreement.
// See docs/planning/LOCALE_FORMAT_CONTRACT.md#f4-1-separate-dialect-locale-and-target.
type Dialect uint8

const (
	Vba Dialect = iota
	Vb6
)

func (d Dialect) Valid() bool { return d == Vba || d == Vb6 }

func (d Dialect) String() string {
	switch d {
	case Vba:
		return "vba"
	case Vb6:
		return "vb6"
	}
	return "invalid"
}
