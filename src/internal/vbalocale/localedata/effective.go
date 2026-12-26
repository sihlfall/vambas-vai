package localedata

import (
	"bytes"
	_ "embed"
	"encoding/json"
	"fmt"
	"reflect"
	"strconv"
	"strings"
)

// LCIDs are identifiers from MS-LCID §2.2 (revision 16.0, 2024-04-23),
// https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-lcid/63d3d639-7fd2-4afb-abbe-0d5b5551eef8.
// They are not inferred from CLDR or captured Windows data.
var LCIDs = map[string]uint32{
	"en-US": 0x0409, "en-GB": 0x0809, "de-CH": 0x0807, "de-DE": 0x0407,
	"fr-FR": 0x040c, "fr-CH": 0x100c, "it-CH": 0x0810, "tr-TR": 0x041f,
	"invariant": 0x007f,
}

type Decision struct {
	Locale    string `json:"locale"`
	Field     string `json:"field"`
	CLDR      any    `json:"cldr"`
	Windows   any    `json:"windows"`
	Effective any    `json:"effective"`
	Build     string `json:"build"`
	Reason    string `json:"reason"`
}

//go:embed deviations.json
var decisionsJSON []byte

// Fields is a flattened Windows-shaped numeric definition. A nil baseline
// means that CLDR does not supply that Windows setting, never an ISO default.
type Fields map[string]any

// MapCLDR accepts only patterns with a unique mapping to the Windows modes.
// Pattern whitespace maps to NLS's space flag; its Unicode identity remains
// preserved in the source bundle, rather than being used as a separator.
func MapCLDR(source SourceLocale) (Fields, error) {
	get := func(key string) string { return source.Fields[key].Value }
	decimalPattern := get("decimalPattern")
	if decimalPattern != "#,##0.###" {
		return nil, fmt.Errorf("%s: ambiguous decimal pattern %q", source.Name, decimalPattern)
	}
	pattern := get("currencyPattern")
	if get("currencyRounding") != "0" {
		return nil, fmt.Errorf("%s: unsupported currency rounding", source.Name)
	}
	parts := strings.Split(pattern, ";")
	if len(parts) > 2 {
		return nil, fmt.Errorf("%s: ambiguous currency pattern", source.Name)
	}
	simplify := func(s string) string {
		return strings.NewReplacer("#,##0.00", "n", "¤", "$", "\u00a0", " ", "\u202f", " ").Replace(s)
	}
	positive := simplify(parts[0])
	negative := "-" + positive
	if len(parts) == 2 {
		negative = simplify(parts[1])
	}
	mode := func(value string, patterns []string) (float64, error) {
		for i, p := range patterns {
			if p == value {
				return float64(i), nil
			}
		}
		return 0, fmt.Errorf("%s: ambiguous currency affix %q", source.Name, value)
	}
	pos, err := mode(positive, []string{"$n", "n$", "$ n", "n $"})
	if err != nil {
		return nil, err
	}
	neg, err := mode(negative, []string{"($n)", "-$n", "$-n", "$n-", "(n$)", "-n$", "n-$", "n$-", "-n $", "-$ n", "n $-", "$ n-", "$ -n", "n- $", "($ n)", "(n $)"})
	if err != nil {
		return nil, err
	}
	currencyDecimal, currencyGroup := get("decimal"), get("group")
	for _, key := range []string{"currencyDecimal", "currencySpecificDecimal"} {
		if v := get(key); v != "" {
			currencyDecimal = v
		}
	}
	for _, key := range []string{"currencyGroup", "currencySpecificGroup"} {
		if v := get(key); v != "" {
			currencyGroup = v
		}
	}
	digits, err := strconv.Atoi(get("currencyDigits"))
	if err != nil {
		return nil, err
	}
	fields := Fields{
		"number.decimalSeparator": get("decimal"), "number.groupSeparator": get("group"),
		"number.grouping": "3;0", "number.negativeSign": get("minusSign"),
		"number.negativeFormat": float64(1), "number.leadingZero": true,
		"number.digits":   nil,
		"currency.symbol": get("currencySymbol"), "currency.decimalSeparator": currencyDecimal,
		"currency.groupSeparator": currencyGroup, "currency.grouping": "3;0",
		"currency.positiveFormat": pos, "currency.negativeFormat": neg,
		"currency.digits": float64(digits), "boolean.true": nil, "boolean.false": nil,
	}
	if err := mapDateCLDR(fields, source); err != nil {
		return nil, err
	}
	// The pinned CLDR subset predates the Format-family extension. Every new
	// effective setting has a reviewed decision, with policy distinguished from
	// Windows observations. Do not infer these fields from unrelated patterns.
	for _, key := range formattingFields {
		fields[key] = nil
	}
	return fields, nil
}

var formattingFields = []string{
	"collationLocale", "number.groupDigits", "currency.groupDigits", "currency.leadingZero",
	"percent.symbol", "percent.decimalSeparator", "percent.groupSeparator", "percent.grouping",
	"percent.groupDigits", "percent.negativeFormat", "percent.leadingZero", "percent.digits",
	"date.mediumDate", "date.mediumTime", "date.shortTime", "date.dateSeparator", "date.timeSeparator",
	"date.emulateVbaWeekNumberBug",
}

func Decisions() ([]Decision, error) {
	var decisions []Decision
	err := decode(bytes.NewReader(decisionsJSON), &decisions)
	return decisions, err
}

// Effective applies only reviewed decisions whose exact CLDR baseline still
// matches. A changed baseline or a now-redundant deviation fails generation.
func Effective() ([]Definition, error) {
	sources, err := CLDRSources()
	if err != nil {
		return nil, err
	}
	decisions, err := Decisions()
	if err != nil {
		return nil, err
	}
	return BuildEffective(sources, decisions)
}

func BuildEffective(sources *Sources, decisions []Decision) ([]Definition, error) {
	baselines := map[string]Fields{}
	names := []string{}
	for _, source := range sources.Locales {
		fields, err := MapCLDR(source)
		if err != nil {
			return nil, err
		}
		baselines[source.Name] = fields
		names = append(names, source.Name)
	}
	if len(names) != 8 {
		return nil, fmt.Errorf("expected eight reviewed CLDR locales")
	}
	names = append(names, "invariant")
	fields := Fields{}
	for key := range baselines[names[0]] {
		fields[key] = nil
	}
	baselines["invariant"] = fields
	seen := map[string]bool{}
	for _, d := range decisions {
		fields := baselines[d.Locale]
		original, ok := fields[d.Field]
		key := d.Locale + "/" + d.Field
		if !ok || seen[key] || d.Build == "" || d.Reason == "" || d.Effective == nil || (d.Windows != nil && !reflect.DeepEqual(d.Windows, d.Effective)) ||
			!reflect.DeepEqual(original, d.CLDR) || reflect.DeepEqual(original, d.Effective) {
			return nil, fmt.Errorf("invalid or stale locale decision %s", key)
		}
		seen[key] = true
		fields[d.Field] = d.Effective
	}
	result := []Definition{}
	for _, name := range names {
		if LCIDs[name] == 0 {
			return nil, fmt.Errorf("missing published LCID for %s", name)
		}
		value := map[string]any{"schemaVersion": 3, "name": name, "lcid": LCIDs[name]}
		for field, v := range baselines[name] {
			if v == nil {
				return nil, fmt.Errorf("%s: unreviewed field %s", name, field)
			}
			parts := strings.SplitN(field, ".", 2)
			if len(parts) == 1 {
				value[field] = v
				continue
			}
			group, ok := value[parts[0]].(map[string]any)
			if !ok {
				group = map[string]any{}
				value[parts[0]] = group
			}
			group[parts[1]] = v
		}
		b, err := json.Marshal(value)
		if err != nil {
			return nil, err
		}
		definition, err := ParseDefinition(bytes.NewReader(b))
		if err != nil {
			return nil, err
		}
		result = append(result, *definition)
	}
	return result, nil
}
