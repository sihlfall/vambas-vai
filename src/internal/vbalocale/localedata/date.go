package localedata

import (
	"fmt"
	"strings"
)

// Map CLDR's Gregorian alphabet to NLS, preserving literals and Unicode spaces.
// Unsupported skeletons are errors; deviations then record the Windows choices.
func windowsPattern(pattern string, date bool) (string, error) {
	var out strings.Builder
	quote := false
	for i := 0; i < len(pattern); {
		c := pattern[i]
		if c == '\'' {
			out.WriteByte(c)
			if i+1 < len(pattern) && pattern[i+1] == '\'' {
				out.WriteByte(c)
				i += 2
				continue
			}
			quote = !quote
			i++
			continue
		}
		if quote || c < 'A' || c > 'z' || c > 'Z' && c < 'a' {
			out.WriteByte(c)
			i++
			continue
		}
		j := i + 1
		for j < len(pattern) && pattern[j] == c {
			j++
		}
		n := j - i
		switch c {
		case 'E':
			if n > 4 {
				return "", fmt.Errorf("unsupported CLDR weekday width")
			}
			if n < 4 {
				out.WriteString("ddd")
			} else {
				out.WriteString("dddd")
			}
		case 'a':
			out.WriteString("tt")
		case 'y':
			if n == 1 {
				n = 4
			}
			out.WriteString(strings.Repeat("y", n))
		case 'd', 'M', 'H', 'h', 'm', 's':
			out.WriteString(pattern[i:j])
		default:
			return "", fmt.Errorf("unsupported CLDR date token %q", pattern[i:j])
		}
		i = j
	}
	result := out.String()
	if !ValidPattern(result, date) {
		return "", fmt.Errorf("unsupported CLDR pattern %q", pattern)
	}
	return result, nil
}

func mapDateCLDR(fields Fields, source SourceLocale) error {
	for _, key := range []string{"shortDate", "longDate", "timeFormat"} {
		value, err := windowsPattern(source.Fields["date."+key].Value, key != "timeFormat")
		if err != nil {
			return fmt.Errorf("%s: %w", source.Name, err)
		}
		fields["date."+key] = value
	}
	for _, key := range []string{"am", "pm"} {
		fields["date."+key] = source.Fields["date."+key].Value
	}
	for _, group := range []struct {
		name  string
		count int
	}{
		{"months", 12}, {"abbreviatedMonths", 12}, {"genitiveMonths", 12}, {"abbreviatedGenitiveMonths", 12},
		{"days", 7}, {"abbreviatedDays", 7},
	} {
		values := make([]any, group.count)
		for i := range values {
			values[i] = source.Fields[fmt.Sprintf("date.%s.%d", group.name, i+1)].Value
		}
		fields["date."+group.name] = values
	}
	// Regional week metadata and the Windows year window are reviewed separately.
	day := source.Fields["date.firstDayOfWeek"].Value
	index := -1
	for i, v := range []string{"mon", "tue", "wed", "thu", "fri", "sat", "sun"} {
		if v == day {
			index = i
		}
	}
	if index < 0 {
		return fmt.Errorf("invalid CLDR first day %q", day)
	}
	fields["date.firstDayOfWeek"] = float64(index)
	switch source.Fields["date.firstWeekOfYear"].Value {
	case "1":
		fields["date.firstWeekOfYear"] = float64(0)
	case "4":
		fields["date.firstWeekOfYear"] = float64(2)
	default:
		return fmt.Errorf("ambiguous CLDR minimum days")
	}
	fields["date.twoDigitYearMax"] = nil
	return nil
}
