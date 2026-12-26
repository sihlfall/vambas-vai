package localedata

import (
	"bytes"
	_ "embed"
	"encoding/hex"
	"fmt"
	"io"
	"path"
	"strconv"
	"strings"
	"time"
)

type Release struct {
	Version         string `json:"version"`
	Archive         string `json:"archive"`
	SHA256          string `json:"sha256"`
	SHA512          string `json:"sha512"`
	PublishedHashes string `json:"publishedHashes"`
}

type SourceFile struct {
	Path   string `json:"path"`
	SHA256 string `json:"sha256"`
}

// SourceValue retains the exact CLDR text and the provider after inheritance.
// Path is an XPath in the source file; it is provenance, never executable code.
type SourceValue struct {
	Value    string `json:"value"`
	File     string `json:"file"`
	Path     string `json:"path"`
	Draft    string `json:"draft,omitempty"`
	Fallback string `json:"fallback,omitempty"`
}

type SourceLocale struct {
	Name        string                 `json:"name"`
	CLDRLocale  string                 `json:"cldrLocale"`
	Territory   string                 `json:"territory"`
	Inheritance []string               `json:"inheritance"`
	Fields      map[string]SourceValue `json:"fields"`
}

// Sources is CLDR evidence only. It deliberately has no Windows LCIDs, Boolean
// translations, Windows numeric defaults or inferred invariant-locale mapping.
type Sources struct {
	SchemaVersion int            `json:"schemaVersion"`
	Kind          string         `json:"kind"`
	Release       Release        `json:"release"`
	AsOf          string         `json:"asOf"`
	Files         []SourceFile   `json:"files"`
	Locales       []SourceLocale `json:"locales"`
}

//go:embed cldr-49.json
var cldrJSON []byte

// CLDRSources reads the checked-in source subset, without network or sibling
// repository access. Callers receive a fresh copy, including maps and slices.
func CLDRSources() (*Sources, error) {
	return ReadSources(bytes.NewReader(cldrJSON))
}

var requiredFields = []string{
	"numberingSystem", "decimal", "group", "plusSign", "minusSign",
	"minimumGroupingDigits", "decimalPattern", "currencyPattern",
	"beforeCurrency.currencyMatch", "beforeCurrency.surroundingMatch", "beforeCurrency.insertBetween",
	"afterCurrency.currencyMatch", "afterCurrency.surroundingMatch", "afterCurrency.insertBetween",
	"currencyCode", "currencySymbol", "currencyDigits", "currencyRounding",
}

func digest(text string, size int) bool {
	b, err := hex.DecodeString(text)
	return err == nil && len(b) == size && strings.ToLower(text) == text
}

func ReadSources(r io.Reader) (*Sources, error) {
	var s Sources
	if err := decode(r, &s); err != nil {
		return nil, err
	}
	if s.SchemaVersion != 1 || s.Kind != "cldr-numeric-source" {
		return nil, fmt.Errorf("unsupported CLDR source schema")
	}
	if _, err := time.Parse("2006-01-02", s.AsOf); err != nil {
		return nil, fmt.Errorf("invalid currency selection date: %w", err)
	}
	if s.Release.Version == "" || !digest(s.Release.SHA256, 32) || !digest(s.Release.SHA512, 64) ||
		!strings.HasPrefix(s.Release.Archive, "https://www.unicode.org/Public/cldr/") ||
		!strings.HasPrefix(s.Release.PublishedHashes, "https://www.unicode.org/Public/cldr/") {
		return nil, fmt.Errorf("incomplete CLDR release provenance")
	}
	files := make(map[string]bool)
	for _, file := range s.Files {
		if files[file.Path] || path.Clean(file.Path) != file.Path || !strings.HasPrefix(file.Path, "common/") ||
			!strings.HasSuffix(file.Path, ".xml") || !digest(file.SHA256, 32) {
			return nil, fmt.Errorf("invalid or duplicate CLDR source file: %s", file.Path)
		}
		files[file.Path] = true
	}
	allowed := make(map[string]bool)
	for _, field := range append(requiredFields, dateSourceFields()...) {
		allowed[field] = true
	}
	for _, field := range []string{"currencyDecimal", "currencyGroup", "currencyAlphaPattern", "currencySpecificDecimal", "currencySpecificGroup"} {
		allowed[field] = true
	}
	if len(s.Locales) == 0 {
		return nil, fmt.Errorf("CLDR source locales are missing")
	}
	seen := make(map[string]bool)
	for _, locale := range s.Locales {
		if !localeName.MatchString(locale.Name) || seen[strings.ToLower(locale.Name)] ||
			locale.Name == "iso" || locale.Name == "invariant" ||
			locale.CLDRLocale != strings.ReplaceAll(locale.Name, "-", "_") ||
			len(locale.Territory) != 2 || !strings.HasSuffix(locale.Name, "-"+locale.Territory) {
			return nil, fmt.Errorf("invalid or duplicate CLDR source locale: %s", locale.Name)
		}
		seen[strings.ToLower(locale.Name)] = true
		chain := locale.Inheritance
		if len(chain) < 2 || chain[0] != locale.CLDRLocale || chain[len(chain)-1] != "root" {
			return nil, fmt.Errorf("%s: incomplete CLDR inheritance", locale.Name)
		}
		ancestors := make(map[string]bool)
		for _, ancestor := range chain {
			if ancestors[ancestor] || !files["common/main/"+ancestor+".xml"] {
				return nil, fmt.Errorf("%s: cyclic or unsourced CLDR inheritance", locale.Name)
			}
			ancestors[ancestor] = true
		}
		for _, field := range append(requiredFields, dateSourceFields()...) {
			if _, ok := locale.Fields[field]; !ok {
				return nil, fmt.Errorf("%s: missing CLDR field %s", locale.Name, field)
			}
		}
		for field, value := range locale.Fields {
			if !allowed[field] || !text(value.Value, true) || value.Value == "↑↑↑" || value.Value == "∅∅∅" || !files[value.File] ||
				(!strings.HasPrefix(value.Path, "ldml/numbers/") && !strings.HasPrefix(value.Path, "ldml/dates/") && !strings.HasPrefix(value.Path, "supplementalData/currencyData/") && !strings.HasPrefix(value.Path, "supplementalData/weekData/")) ||
				(value.Draft != "" && value.Draft != "approved" && value.Draft != "contributed") {
				return nil, fmt.Errorf("%s: invalid CLDR field %s", locale.Name, field)
			}
			if value.File != "common/supplemental/supplementalData.xml" &&
				!ancestors[strings.TrimSuffix(strings.TrimPrefix(value.File, "common/main/"), ".xml")] {
				return nil, fmt.Errorf("%s: unrelated provider for %s", locale.Name, field)
			}
			if value.Fallback != "" && (field != "currencySymbol" || value.Fallback != "currencyCode" ||
				value.Value != locale.Fields["currencyCode"].Value) {
				return nil, fmt.Errorf("%s: invalid CLDR fallback for %s", locale.Name, field)
			}
		}
		if locale.Fields["numberingSystem"].Value != "latn" {
			return nil, fmt.Errorf("%s: unsupported numbering system", locale.Name)
		}
		code := locale.Fields["currencyCode"].Value
		if len(code) != 3 || strings.Trim(code, "ABCDEFGHIJKLMNOPQRSTUVWXYZ") != "" {
			return nil, fmt.Errorf("%s: invalid CLDR currency code", locale.Name)
		}
		for _, field := range []string{"currencyDigits", "currencyRounding", "minimumGroupingDigits"} {
			n, err := strconv.ParseUint(locale.Fields[field].Value, 10, 32)
			if err != nil || field == "currencyDigits" && n > 9 || field == "minimumGroupingDigits" && n == 0 {
				return nil, fmt.Errorf("%s: invalid CLDR numeric field %s", locale.Name, field)
			}
		}
	}
	return &s, nil
}

func dateSourceFields() []string {
	fields := []string{"date.shortDate", "date.longDate", "date.timeFormat", "date.am", "date.pm", "date.firstDayOfWeek", "date.firstWeekOfYear"}
	for _, group := range []struct {
		name  string
		count int
	}{
		{"months", 12}, {"abbreviatedMonths", 12}, {"genitiveMonths", 12}, {"abbreviatedGenitiveMonths", 12},
		{"days", 7}, {"abbreviatedDays", 7},
	} {
		for i := 1; i <= group.count; i++ {
			fields = append(fields, fmt.Sprintf("date.%s.%d", group.name, i))
		}
	}
	return fields
}
