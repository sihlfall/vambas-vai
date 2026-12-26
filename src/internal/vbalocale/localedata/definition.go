// Package localedata defines the persistent locale data contracts.
// CLDR source inputs are separate from complete, effective locale definitions.
// Neither contract enables named locales in the compiler or runtime by itself.
package localedata

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"regexp"
	"strings"
	"unicode/utf8"

	"golang.org/x/text/collate"
	"golang.org/x/text/language"
)

// Definition is the version 3 conversion and formatting locale-file contract.
// Pointer fields distinguish a missing setting from an explicit zero or false.
// Windows mode numbers and grouping syntax retain their NLS meanings.
type Definition struct {
	SchemaVersion   int       `json:"schemaVersion"`
	Name            string    `json:"name"`
	CollationLocale string    `json:"collationLocale"`
	LCID            uint32    `json:"lcid,omitempty"`
	Number          *Number   `json:"number"`
	Currency        *Currency `json:"currency"`
	Percent         *Percent  `json:"percent"`
	Boolean         *Boolean  `json:"boolean"`
	Date            *Date     `json:"date"`
}

type Number struct {
	DecimalSeparator string  `json:"decimalSeparator"`
	GroupSeparator   *string `json:"groupSeparator"`
	Grouping         string  `json:"grouping"`
	GroupDigits      *bool   `json:"groupDigits"`
	NegativeSign     string  `json:"negativeSign"`
	NegativeFormat   *uint8  `json:"negativeFormat"`
	LeadingZero      *bool   `json:"leadingZero"`
	Digits           *uint8  `json:"digits"`
}

type Currency struct {
	Symbol           string  `json:"symbol"`
	DecimalSeparator string  `json:"decimalSeparator"`
	GroupSeparator   *string `json:"groupSeparator"`
	Grouping         string  `json:"grouping"`
	GroupDigits      *bool   `json:"groupDigits"`
	LeadingZero      *bool   `json:"leadingZero"`
	PositiveFormat   *uint8  `json:"positiveFormat"`
	NegativeFormat   *uint8  `json:"negativeFormat"`
	Digits           *uint8  `json:"digits"`
}

// Percent has effective formatting settings, not raw NLS percent modes.
// The symbol follows the numeric portion; negativeFormat uses INEGNUMBER codes.
// P7 did not isolate the NLS percent fields or the leading-zero dependency.
type Percent struct {
	Symbol           string  `json:"symbol"`
	DecimalSeparator string  `json:"decimalSeparator"`
	GroupSeparator   *string `json:"groupSeparator"`
	Grouping         string  `json:"grouping"`
	GroupDigits      *bool   `json:"groupDigits"`
	NegativeFormat   *uint8  `json:"negativeFormat"`
	LeadingZero      *bool   `json:"leadingZero"`
	Digits           *uint8  `json:"digits"`
}

// Boolean contains the spellings used by VBA conversions. Localized OleAut32
// VARIANT_LOCALBOOL spellings are separate evidence, not VBA conversion defaults.
type Boolean struct {
	True  string `json:"true"`
	False string `json:"false"`
}

// Date contains Gregorian Windows patterns and names. Day arrays start on Monday.
// Empty AM/PM designators are meaningful; every month/day name is explicit.
type Date struct {
	ShortDate                 string   `json:"shortDate"`
	LongDate                  string   `json:"longDate"`
	MediumDate                string   `json:"mediumDate"`
	TimeFormat                string   `json:"timeFormat"`
	MediumTime                string   `json:"mediumTime"`
	ShortTime                 string   `json:"shortTime"`
	DateSeparator             *string  `json:"dateSeparator"`
	TimeSeparator             *string  `json:"timeSeparator"`
	AM                        string   `json:"am"`
	PM                        string   `json:"pm"`
	Months                    []string `json:"months"`
	AbbreviatedMonths         []string `json:"abbreviatedMonths"`
	GenitiveMonths            []string `json:"genitiveMonths"`
	AbbreviatedGenitiveMonths []string `json:"abbreviatedGenitiveMonths"`
	Days                      []string `json:"days"`
	AbbreviatedDays           []string `json:"abbreviatedDays"`
	FirstDayOfWeek            *uint8   `json:"firstDayOfWeek"`
	FirstWeekOfYear           *uint8   `json:"firstWeekOfYear"`
	TwoDigitYearMax           *uint16  `json:"twoDigitYearMax"`
	EmulateVbaWeekNumberBug   *bool    `json:"emulateVbaWeekNumberBug"`
}

// ValidPattern checks the supported Windows pattern alphabet, quoting and bound.
// Limiting patterns and names bounds the stack buffer used by the C formatter.
func ValidPattern(pattern string, date bool) bool {
	if !text(pattern, true) || len(pattern) > 128 {
		return false
	}
	quoted := false
	for i := 0; i < len(pattern); {
		c := pattern[i]
		if c == '\'' {
			if i+1 < len(pattern) && pattern[i+1] == '\'' {
				i += 2
				continue
			}
			quoted = !quoted
			i++
			continue
		}
		if !quoted && (c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z') {
			allowed := "Hhmst"
			if date {
				allowed = "dMy"
			}
			if !strings.ContainsRune(allowed, rune(c)) {
				return false
			}
			j := i + 1
			for j < len(pattern) && pattern[j] == c {
				j++
			}
			max := 2
			if date {
				max = 4
			}
			if j-i > max {
				return false
			}
			i = j
		} else {
			i++
		}
	}
	return !quoted
}

func validDate(d *Date) bool {
	if d == nil || !ValidPattern(d.ShortDate, true) || !ValidPattern(d.LongDate, true) ||
		!ValidPattern(d.MediumDate, true) || !ValidPattern(d.TimeFormat, false) ||
		!ValidPattern(d.MediumTime, false) || !ValidPattern(d.ShortTime, false) ||
		d.DateSeparator == nil || !text(*d.DateSeparator, false) || len(*d.DateSeparator) > 64 ||
		d.TimeSeparator == nil || !text(*d.TimeSeparator, false) || len(*d.TimeSeparator) > 64 ||
		d.EmulateVbaWeekNumberBug == nil || !text(d.AM, false) || !text(d.PM, false) ||
		len(d.AM) > 64 || len(d.PM) > 64 || !mode(d.FirstDayOfWeek, 6) || !mode(d.FirstWeekOfYear, 2) ||
		d.TwoDigitYearMax == nil || *d.TwoDigitYearMax < 99 || *d.TwoDigitYearMax > 9999 {
		return false
	}
	for _, names := range []struct {
		values []string
		count  int
	}{
		{d.Months, 12}, {d.AbbreviatedMonths, 12}, {d.GenitiveMonths, 12}, {d.AbbreviatedGenitiveMonths, 12},
		{d.Days, 7}, {d.AbbreviatedDays, 7},
	} {
		if len(names.values) != names.count {
			return false
		}
		for _, name := range names.values {
			if !text(name, true) || len(name) > 64 {
				return false
			}
		}
	}
	return true
}

var localeName = regexp.MustCompile(`^[A-Za-z0-9][A-Za-z0-9_-]*$`)
var grouping = regexp.MustCompile(`^(0|[1-9](;[1-9])*(;0)?)$`)

func decode(r io.Reader, out any) error {
	d := json.NewDecoder(r)
	d.DisallowUnknownFields()
	if err := d.Decode(out); err != nil {
		return err
	}
	var extra any
	if err := d.Decode(&extra); err != io.EOF {
		if err != nil {
			return err
		}
		return fmt.Errorf("unexpected data after JSON document")
	}
	return nil
}

func text(value string, nonempty bool) bool {
	return (!nonempty || value != "") && utf8.ValidString(value) && !strings.ContainsRune(value, 0)
}

func mode(value *uint8, max uint8) bool {
	return value != nil && *value <= max
}

func separators(decimal string, group *string, groups string) bool {
	return group != nil && text(decimal, true) && text(*group, false) && grouping.MatchString(groups) &&
		(groups == "0" || *group != "") && (*group == "" || decimal != *group)
}

// ParseDefinition rejects incomplete definitions rather than filling missing
// Windows settings with CLDR or ISO guesses. See locale.schema.json.
func ParseDefinition(r io.Reader) (*Definition, error) {
	// Check the version before interpreting its shape so old files get an
	// actionable upgrade error even when they lack every new required field.
	var raw json.RawMessage
	if err := decode(r, &raw); err != nil {
		return nil, err
	}
	var version struct {
		SchemaVersion int `json:"schemaVersion"`
	}
	if err := json.Unmarshal(raw, &version); err != nil {
		return nil, err
	}
	if version.SchemaVersion != 3 {
		return nil, fmt.Errorf("unsupported locale schema version %d: upgrade to version 3 with explicit formatting and collation settings, or re-export the locale", version.SchemaVersion)
	}
	var d Definition
	if err := decode(bytes.NewReader(raw), &d); err != nil {
		return nil, err
	}
	if !localeName.MatchString(d.Name) {
		return nil, fmt.Errorf("invalid locale identity")
	}
	if !ValidCollation(d.CollationLocale) {
		return nil, fmt.Errorf("%s: unsupported collationLocale %q; use root or an exact collation supported by the pinned x/text data", d.Name, d.CollationLocale)
	}
	n := d.Number
	if n == nil || !separators(n.DecimalSeparator, n.GroupSeparator, n.Grouping) ||
		!text(n.NegativeSign, true) || !mode(n.NegativeFormat, 4) ||
		n.GroupDigits == nil || n.LeadingZero == nil || !mode(n.Digits, 9) {
		return nil, fmt.Errorf("%s: incomplete or invalid number data", d.Name)
	}
	c := d.Currency
	if c == nil || !text(c.Symbol, true) ||
		!separators(c.DecimalSeparator, c.GroupSeparator, c.Grouping) ||
		c.GroupDigits == nil || c.LeadingZero == nil ||
		!mode(c.PositiveFormat, 3) || !mode(c.NegativeFormat, 15) || !mode(c.Digits, 9) {
		return nil, fmt.Errorf("%s: incomplete or invalid currency data", d.Name)
	}
	p := d.Percent
	if p == nil || !text(p.Symbol, true) ||
		!separators(p.DecimalSeparator, p.GroupSeparator, p.Grouping) ||
		p.GroupDigits == nil || p.LeadingZero == nil || !mode(p.NegativeFormat, 4) || !mode(p.Digits, 9) {
		return nil, fmt.Errorf("%s: incomplete or invalid percent data", d.Name)
	}
	b := d.Boolean
	if b == nil || !text(b.True, true) || !text(b.False, true) || strings.EqualFold(b.True, b.False) {
		return nil, fmt.Errorf("%s: incomplete or invalid Boolean data", d.Name)
	}
	if !validDate(d.Date) {
		return nil, fmt.Errorf("%s: incomplete or invalid Gregorian Date data", d.Name)
	}
	return &d, nil
}

// ValidCollation accepts the complete pinned tailoring set, including Unicode
// collation extensions, without silently matching unsupported tags to a parent.
// Regional tables explicitly select an available tailoring (e.g. fr for fr-CH).
func ValidCollation(name string) bool {
	if name == "root" {
		return true
	}
	tag, err := language.Parse(name)
	if err != nil || name == "" {
		return false
	}
	for _, supported := range collate.Supported() {
		if tag == supported {
			return true
		}
	}
	return false
}

// Presence matters for the two designators: an explicit empty string is valid.
func (d *Date) UnmarshalJSON(raw []byte) error {
	type dateFields Date
	var fields dateFields
	if err := decode(bytes.NewReader(raw), &fields); err != nil {
		return err
	}
	var keys map[string]json.RawMessage
	if err := json.Unmarshal(raw, &keys); err != nil {
		return err
	}
	for _, key := range []string{"am", "pm"} {
		value, ok := keys[key]
		if !ok || bytes.Equal(value, []byte("null")) {
			return fmt.Errorf("missing Date %s", key)
		}
	}
	*d = Date(fields)
	return nil
}
