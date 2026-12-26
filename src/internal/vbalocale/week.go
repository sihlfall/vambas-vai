package vbalocale

import (
	"math"
	"strconv"
	"time"
)

// FormatWeekPicture uses the rounded civil date and the Format-family legacy
// rule for a complete w or ww picture.
func (t Table) FormatWeekPicture(n float64, first, week int32, weekday bool) (string, Error) {
	day, _, code := formatDateParts(n)
	if code != 0 {
		return "", code
	}
	part, code := t.WeekPart(float64(day), first, week, weekday, true)
	return strconv.Itoa(int(part)), code
}

// WeekPart returns a VBA weekday or week number. An omitted selector is 1,
// and an explicit zero takes the corresponding setting from the table.
// The caller selects the legacy calculation by entry point and dialect.
func (t Table) WeekPart(date float64, first, rule int32, weekday, legacy bool) (int16, Error) {
	if first < 0 || first > 7 || rule < 0 || rule > 3 {
		return 0, 5
	}
	if !ValidDate(date) {
		return 0, Overflow
	}
	if first == 0 {
		first = (int32(t.Date.FirstDayOfWeek)+1)%7 + 1
	}
	if rule == 0 {
		rule = [...]int32{1, 3, 2}[t.Date.FirstWeekOfYear]
	}
	day := time.Unix(dateEpoch+int64(math.Trunc(date))*86400, 0).UTC()
	if weekday {
		return int16((int32(day.Weekday())+8-first)%7 + 1), 0
	}
	year := day.Year()
	start := firstWeekStart(year, first, rule)
	if day.Before(start) {
		start = firstWeekStart(year-1, first, rule)
	} else if rule != 1 {
		next := firstWeekStart(year+1, first, rule)
		// See the P7 audit in llvm/audits/locale-data/2026-12-20-p7 and
		// Microsoft's report of the year-end week-number bug:
		// https://learn.microsoft.com/en-us/office/troubleshoot/access/functions-return-wrong-week-number
		skip := legacy && t.Date.EmulateVbaWeekNumberBug && rule == 2 &&
			day.Equal(next) && time.Date(year+1, time.March, 0, 0, 0, 0, 0, time.UTC).Day() == 29
		if !day.Before(next) && !skip {
			start = next
		}
	}
	return int16((day.Unix()-start.Unix())/(7*86400) + 1), 0
}

func firstWeekStart(year int, first, rule int32) time.Time {
	jan := time.Date(year, time.January, 1, 0, 0, 0, 0, time.UTC)
	offset := (int32(jan.Weekday()) + 8 - first) % 7
	minimum := [...]int32{1, 4, 7}[rule-1]
	if 7-offset < minimum {
		offset -= 7
	}
	return jan.AddDate(0, 0, -int(offset))
}
