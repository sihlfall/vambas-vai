package vbalocale

import (
	"math"
	"time"
	"unicode/utf16"
)

const dateEpoch = -2209161600 // 1899-12-30, in Unix seconds.

func ValidDate(n float64) bool {
	return !math.IsNaN(n) && n > -657435 && n < 2958466
}

// ParseDate accepts only ISO calendar dates, whole-second times and their
// space-separated combination. This is distinct from CDate's numeric fallback
// and from the file protocol, which also accepts T as a separator.
func ParseDate(text string) (float64, Error) {
	text = trim(text, true)
	pattern := ""
	switch len(text) {
	case 8:
		pattern = "15:04:05"
	case 10:
		pattern = "2006-01-02"
	case 19:
		pattern = "2006-01-02 15:04:05"
	default:
		return 0, TypeMismatch
	}
	// time.Parse permits single-digit fields and fractional seconds. Require
	// exactly the grammar shared with the runtime before using its calendar.
	for i := range len(text) {
		separator := byte(0)
		switch {
		case len(text) != 8 && (i == 4 || i == 7):
			separator = '-'
		case len(text) == 19 && i == 10:
			separator = ' '
		case len(text) == 8 && (i == 2 || i == 5), len(text) == 19 && (i == 13 || i == 16):
			separator = ':'
		}
		if separator != 0 {
			if text[i] != separator {
				return 0, TypeMismatch
			}
		} else if text[i] < '0' || text[i] > '9' {
			return 0, TypeMismatch
		}
	}
	d, err := time.Parse(pattern, text)
	if err != nil || len(text) != 8 && d.Year() < 100 {
		return 0, TypeMismatch
	}
	seconds := float64(d.Hour()*3600+d.Minute()*60+d.Second()) / 86400
	if len(text) == 8 {
		return seconds, 0
	}
	days := (time.Date(d.Year(), d.Month(), d.Day(), 0, 0, 0, 0, time.UTC).Unix() - dateEpoch) / 86400
	if days < 0 {
		return float64(days) - seconds, 0
	}
	return float64(days) + seconds, 0
}

// ConvertDate implements String -> Date, including VBA's numeric serial
// fallback. IsDate and DateValue/TimeValue use ParseDate instead.
func ConvertDate(text string) (float64, Error) {
	if n, error := ParseDate(text); error == 0 {
		return n, 0
	}
	n, error := ParseDouble(text)
	if error != 0 || !ValidDate(n) {
		return 0, TypeMismatch
	}
	return n, 0
}

func DateSeconds(n float64) int {
	return min(86399, int(math.Floor(math.Abs(n-math.Trunc(n))*86400+0.0001)))
}

// ParseDatePart mirrors DateValue/TimeValue's bounded prepared String worker.
func ParseDatePart(text string, timeOnly bool) (float64, Error) {
	if len(utf16.Encode([]rune(text))) > 128 {
		return 0, TypeMismatch
	}
	n, error := ParseDate(text)
	if error != 0 {
		return 0, error
	}
	if timeOnly {
		return float64(DateSeconds(n)) / 86400, 0
	}
	return math.Trunc(n), 0
}

// FormatDate follows VB's choice of date-only, time-only and combined output,
// with project-defined ISO patterns. Fractional seconds are discarded.
func FormatDate(n float64) (string, Error) {
	if !ValidDate(n) {
		return "", Overflow
	}
	seconds := DateSeconds(n)
	d := time.Unix(dateEpoch+int64(math.Trunc(n))*86400+int64(seconds), 0).UTC()
	if seconds == 0 {
		return d.Format("2006-01-02"), 0
	}
	if math.Trunc(n) == 0 {
		return d.Format("15:04:05"), 0
	}
	return d.Format("2006-01-02 15:04:05"), 0
}
