// Package vbadate implements deterministic VBA literal/calendar rules shared by
// syntax and semantic consumers, without locale, local time zone, or clock input.
package vbadate

import (
	"errors"
	"math"
	"strconv"
	"strings"
	"time"
	"unicode/utf8"

	"sihlfall.ch/vambas-vai/identifiers"
)

// DefaultYear is the implementation-defined CY in MS-VBAL 3.3.3. A fixed leap
// year makes yearless literals deterministic, including February 29.
const DefaultYear = 2000

func Valid(value float64) bool {
	return !math.IsNaN(value) && !math.IsInf(value, 0) && value > -657435 && value < 2958466
}

type part struct {
	text  string
	space bool
}

// ParseLiteral parses the text between # delimiters. Dates use Gregorian rules,
// English month names, and the numeric MDY/YMD/DMY precedence from MS-VBAL 3.3.3.
// Results use the compiler's Automation DATE representation: on pre-epoch dates,
// the magnitude of the fractional part is the positive time of day.
func ParseLiteral(text string) (float64, error) {
	parts, ok := tokenize(text)
	if !ok || len(parts) == 0 {
		return 0, errors.New("Invalid date/time literal")
	}
	if seconds, ok := parseTime(parts); ok {
		return float64(seconds) / 86400, nil
	}
	for _, count := range []int{3, 2} {
		values, next, ok := dateParts(parts, count)
		if !ok {
			continue
		}
		seconds := 0
		if next < len(parts) {
			if !parts[next].space {
				continue
			}
			seconds, ok = parseTime(parts[next:])
			if !ok {
				continue
			}
		}
		year, month, day, ok := interpretDate(values)
		if !ok {
			continue
		}
		epoch := time.Date(1899, 12, 30, 0, 0, 0, 0, time.UTC).Unix()
		days := (time.Date(year, time.Month(month), day, 0, 0, 0, 0, time.UTC).Unix() - epoch) / 86400
		fraction := float64(seconds) / 86400
		if days < 0 {
			fraction = -fraction
		}
		return float64(days) + fraction, nil
	}
	return 0, errors.New("Invalid or out-of-range date/time literal")
}

func tokenize(text string) ([]part, bool) {
	var parts []part
	space := false
	for pos := 0; pos < len(text); {
		r, width := utf8.DecodeRuneInString(text[pos:])
		if identifiers.IsWhitespace(r) {
			space = true
			pos += width
			continue
		}
		start := pos
		if r >= '0' && r <= '9' {
			for pos < len(text) && text[pos] >= '0' && text[pos] <= '9' {
				pos++
			}
		} else if r >= 'a' && r <= 'z' || r >= 'A' && r <= 'Z' {
			for pos < len(text) && (text[pos] >= 'a' && text[pos] <= 'z' || text[pos] >= 'A' && text[pos] <= 'Z') {
				pos++
			}
		} else if strings.ContainsRune("/-,.:", r) {
			pos += width
		} else {
			return nil, false
		}
		parts = append(parts, part{text: identifiers.Fold(text[start:pos]), space: space})
		space = false
	}
	return parts, true
}

func number(text string) (int, bool) {
	if text == "" || text[0] < '0' || text[0] > '9' {
		return 0, false
	}
	n, err := strconv.Atoi(text)
	return n, err == nil
}

func parseTime(parts []part) (int, bool) {
	if len(parts) == 0 {
		return 0, false
	}
	hour, ok := number(parts[0].text)
	if !ok || hour > 23 {
		return 0, false
	}
	index, minute, second := 1, 0, 0
	colon := func(i int) bool { return i < len(parts) && (parts[i].text == ":" || parts[i].text == ".") }
	if colon(index) {
		if index+1 >= len(parts) {
			return 0, false
		}
		minute, ok = number(parts[index+1].text)
		if !ok || minute > 59 {
			return 0, false
		}
		index += 2
		if colon(index) {
			if index+1 >= len(parts) {
				return 0, false
			}
			second, ok = number(parts[index+1].text)
			if !ok || second > 59 {
				return 0, false
			}
			index += 2
		}
	} else if index == len(parts) {
		return 0, false // An hour alone needs an AM/PM designator.
	}
	if index < len(parts) {
		switch parts[index].text {
		case "pm", "p":
			if hour < 12 {
				hour += 12
			}
		case "am", "a":
			if hour == 12 {
				hour = 0
			}
		default:
			return 0, false
		}
		index++
	}
	return hour*3600 + minute*60 + second, index == len(parts)
}

func monthName(text string) int {
	for i, name := range []string{"january", "february", "march", "april", "may", "june", "july", "august", "september", "october", "november", "december"} {
		if text == name || text == name[:3] {
			return i + 1
		}
	}
	return 0
}

func dateParts(parts []part, count int) ([]part, int, bool) {
	var values []part
	index := 0
	for len(values) < count {
		if index >= len(parts) {
			return nil, 0, false
		}
		if _, numeric := number(parts[index].text); !numeric && monthName(parts[index].text) == 0 {
			return nil, 0, false
		}
		values = append(values, parts[index])
		index++
		if len(values) == count {
			break
		}
		if index < len(parts) && strings.Contains("/-,", parts[index].text) {
			index++
		} else if index >= len(parts) || !parts[index].space {
			return nil, 0, false
		}
	}
	return values, index, true
}

func calendarYear(year int) int {
	if year < 30 {
		return year + 2000
	}
	if year < 100 {
		return year + 1900
	}
	return year
}

func legalDay(year, month, day int) bool {
	if year < 100 || year > 9999 || month < 1 || month > 12 || day < 1 {
		return false
	}
	max := [...]int{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}[month-1]
	if month == 2 && year%4 == 0 && (year%100 != 0 || year%400 == 0) {
		max++
	}
	return day <= max
}

func interpretDate(parts []part) (year, month, day int, ok bool) {
	var nums []int
	for _, p := range parts {
		if n, numeric := number(p.text); numeric {
			nums = append(nums, n)
		} else if named := monthName(p.text); named != 0 && month == 0 {
			month = named
		} else {
			return 0, 0, 0, false
		}
	}
	if month != 0 {
		if len(nums) == 1 {
			if legalDay(DefaultYear, month, nums[0]) {
				return DefaultYear, month, nums[0], true
			}
			year = calendarYear(nums[0])
			return year, month, 1, legalDay(year, month, 1)
		}
		year = calendarYear(nums[1])
		if legalDay(year, month, nums[0]) {
			return year, month, nums[0], true
		}
		year = calendarYear(nums[0])
		return year, month, nums[1], legalDay(year, month, nums[1])
	}
	l, m := nums[0], nums[1]
	if len(nums) == 2 {
		if legalDay(DefaultYear, l, m) {
			return DefaultYear, l, m, true
		}
		if legalDay(DefaultYear, m, l) {
			return DefaultYear, m, l, true
		}
		if legalDay(m, l, 1) {
			return m, l, 1, true
		}
		return l, m, 1, legalDay(l, m, 1)
	}
	r := nums[2]
	if legalDay(calendarYear(r), l, m) {
		return calendarYear(r), l, m, true
	}
	if legalDay(calendarYear(l), m, r) {
		return calendarYear(l), m, r, true
	}
	return calendarYear(r), m, l, legalDay(calendarYear(r), m, l)
}
