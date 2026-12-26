package preprocessor

import (
	"math"
	"strconv"
	"strings"
	"time"
	"unicode"
	"unicode/utf8"

	"sihlfall.ch/vambas-vai/internal/vbalocale"
)

func decimalDigits(s string) bool {
	if s == "" {
		return false
	}
	for _, r := range s {
		if r < '0' || r > '9' {
			return false
		}
	}
	return true
}

var dateEpoch = time.Date(1899, 12, 30, 0, 0, 0, 0, time.UTC)

func dateTime(serial float64) time.Time {
	days := int(math.Trunc(serial))
	seconds := int64(math.Round(math.Abs(serial-math.Trunc(serial)) * 86400))
	if seconds >= 86400 {
		seconds = 86399
	}
	return dateEpoch.AddDate(0, 0, days).Add(time.Duration(seconds) * time.Second)
}

// Date literals keep their source grammar, including US numeric order, a
// deterministic reference year, and the literal's fixed two-digit-year window.
func (l *localeRules) parseDateLiteral(text string) (Value, error) {
	bad := func() (Value, error) {
		return Value{}, evalError(DiagnosticTypeMismatch, "Invalid Date literal %q", text)
	}
	text = strings.TrimSpace(text)
	fields := strings.Fields(text)
	clockStart := -1
	for i, f := range fields {
		if strings.Contains(f, ":") {
			clockStart = i
			break
		}
	}
	if clockStart < 0 && len(fields) >= 2 {
		last := strings.ToUpper(fields[len(fields)-1])
		if last == "AM" || last == "PM" {
			clockStart = len(fields) - 2
		}
	}
	seconds := float64(0)
	if clockStart >= 0 {
		clock := strings.ToUpper(strings.Join(fields[clockStart:], ""))
		ampm := ""
		if strings.HasSuffix(clock, "AM") || strings.HasSuffix(clock, "PM") {
			ampm = clock[len(clock)-2:]
			clock = clock[:len(clock)-2]
		}
		p := strings.Split(clock, ":")
		if len(p) < 1 || len(p) > 3 || !decimalDigits(p[0]) {
			return bad()
		}
		h, err := strconv.Atoi(p[0])
		if err != nil {
			return bad()
		}
		m := 0
		s := float64(0)
		if len(p) > 1 {
			if !decimalDigits(p[1]) {
				return bad()
			}
			m, err = strconv.Atoi(p[1])
			if err != nil {
				return bad()
			}
		}
		if len(p) > 2 {
			secondsParts := strings.Split(p[2], ".")
			if len(secondsParts) > 2 || !decimalDigits(secondsParts[0]) || len(secondsParts) == 2 && !decimalDigits(secondsParts[1]) {
				return bad()
			}
			s, err = strconv.ParseFloat(p[2], 64)
			if err != nil || math.IsNaN(s) {
				return bad()
			}
		}
		if ampm != "" {
			if h < 1 || h > 12 {
				return bad()
			}
			h %= 12
			if ampm == "PM" {
				h += 12
			}
		}
		if h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s >= 60 {
			return bad()
		}
		seconds = float64(h*3600+m*60) + s
		fields = fields[:clockStart]
	}
	if len(fields) == 0 {
		if clockStart < 0 {
			return bad()
		}
		return DateValue(seconds / 86400), nil
	}
	date := strings.Join(fields, " ")
	parts := strings.FieldsFunc(date, func(r rune) bool { return unicode.IsSpace(r) || r == '/' || r == '-' || r == '.' || r == ',' })
	if !strings.ContainsFunc(date, unicode.IsLetter) {
		compact := strings.Join(strings.Fields(date), "")
		separator := rune(0)
		for _, r := range compact {
			if r >= '0' && r <= '9' {
				continue
			}
			if r != '/' && r != '-' && r != '.' || separator != 0 && separator != r {
				return bad()
			}
			separator = r
		}
		if separator == 0 {
			return bad()
		}
		parts = strings.Split(compact, string(separator))
		for _, part := range parts {
			if !decimalDigits(part) {
				return bad()
			}
		}
	}
	if len(parts) < 2 || len(parts) > 3 {
		return bad()
	}
	year, month, day := l.referenceYear, 0, 0
	yearWidth := 4
	monthIndex := -1
	for i, p := range parts {
		if m := l.literalMonth(p); m != 0 {
			month = m
			monthIndex = i
			break
		}
	}
	var err error
	if monthIndex >= 0 {
		if monthIndex > 1 {
			return bad()
		}
		day, err = strconv.Atoi(parts[1-monthIndex])
		if err != nil {
			return bad()
		}
		if len(parts) == 3 {
			yearPart := parts[2]
			if monthIndex == 1 && len(parts[0]) == 4 {
				yearPart = parts[0]
				day, err = strconv.Atoi(parts[2])
				if err != nil {
					return bad()
				}
			}
			yearWidth = len(yearPart)
			year, err = strconv.Atoi(yearPart)
			if err != nil {
				return bad()
			}
		} else if day > 31 || len(parts[1-monthIndex]) == 4 {
			year, yearWidth, day = day, len(parts[1-monthIndex]), 1
		}
	} else {
		a, e := strconv.Atoi(parts[0])
		if e != nil {
			return bad()
		}
		b, e := strconv.Atoi(parts[1])
		if e != nil {
			return bad()
		}
		if len(parts) == 3 && len(parts[0]) == 4 {
			yearWidth = len(parts[0])
			year, month = a, b
			day, err = strconv.Atoi(parts[2])
			if err != nil {
				return bad()
			}
		} else if len(parts) == 2 && (len(parts[0]) == 4 || len(parts[1]) == 4) {
			yearWidth = 4
			year, month, day = b, a, 1
			if len(parts[0]) == 4 {
				year, month = a, b
			}
		} else {
			month, day = a, b
			if month > 12 && day <= 12 {
				month, day = day, month
			}
			if len(parts) == 3 {
				yearWidth = len(parts[2])
				year, err = strconv.Atoi(parts[2])
				if err != nil {
					return bad()
				}
			}
		}
	}
	if year >= 0 && year < 100 && yearWidth <= 2 {
		if year < 30 {
			year += 2000
		} else {
			year += 1900
		}
	}
	if year < 100 || year > 9999 || month < 1 || month > 12 || day < 1 || day > 31 {
		return bad()
	}
	t := time.Date(year, time.Month(month), day, 0, 0, 0, 0, time.UTC)
	if t.Day() != day || int(t.Month()) != month {
		return bad()
	}
	days := (t.Unix() - dateEpoch.Unix()) / 86400
	serial := float64(days)
	if days < 0 {
		serial -= seconds / 86400
	} else {
		serial += seconds / 86400
	}
	return floating(Date, serial)
}

func (l *localeRules) literalMonth(text string) int {
	text = strings.ToLower(text)
	short := utf8.RuneCountInString(text) == 3
	for _, months := range [][12]string{vbalocale.ISOTable().Date.Months, l.table.Date.Months} {
		for i, month := range months {
			month = strings.ToLower(month)
			if text == month || short && strings.HasPrefix(month, text) {
				return i + 1
			}
		}
	}
	return 0
}
