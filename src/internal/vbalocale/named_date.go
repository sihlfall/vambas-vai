package vbalocale

import (
	"math"
	"strconv"
	"strings"
	"time"
	"unicode/utf16"
	"unicode/utf8"
)

// DateNeedsYear is a successful grammar whose value depends on the local clock.
// Compiler clients must leave it at runtime. ParseDateInYear supplies that input
// explicitly for differential tests; no Go conversion twin reads the host clock.
const DateNeedsYear Error = 255

// Identifier matching for the starting Latin-script locales. This does not
// change VBA casing/collation operations, which have a separate locale plan.
func dateLower(c rune, lcid uint32) rune {
	if lcid&0x3ff == 0x1f {
		if c == 'I' {
			return 0x131
		}
		if c == 0x130 {
			return 'i'
		}
	}
	if c == 0x11e || c == 0x15e {
		return c + 1
	}
	if c >= 'A' && c <= 'Z' || c >= 0xC0 && c <= 0xDE && c != 0xD7 {
		return c + 32
	}
	return c
}
func (t Table) datePrefix(text, name string) int {
	length := len(text)
	for _, c := range name {
		if text == "" {
			return 0
		}
		v, n := utf8.DecodeRuneInString(text)
		if dateLower(c, t.LCID) != dateLower(v, t.LCID) {
			return 0
		}
		text = text[n:]
	}
	return length - len(text)
}

type dateToken struct {
	value, digits int
	month         bool
	separator     rune
}

func (t Table) ParseDate(text string) (float64, Error) { return t.ParseDateInYear(text, 0) }

// ParseDateInYear implements the measured flags-0 Automation grammar, without
// CDate's numeric fallback. The input year is used only when text omits a year.
func (t Table) ParseDateInYear(text string, currentYear int) (float64, Error) {
	if t.Name == "iso" {
		return ParseDate(text)
	}
	text = trim(text, true)
	if text == "" || strings.ContainsRune(text, 0) {
		return 0, TypeMismatch
	}
	tokens := []dateToken{}
	meridiem := -1
	universalAM := false
	for len(text) > 0 {
		// The longest locale name wins, so dotted abbreviations remain intact.
		matched := 0
		month := 0
		marker := -1
		for m := range 12 {
			for _, name := range []string{t.Date.Months[m], t.Date.AbbreviatedMonths[m], t.Date.GenitiveMonths[m], t.Date.AbbreviatedGenitiveMonths[m]} {
				if length := t.datePrefix(text, name); length > matched {
					matched, month = length, m+1
				}
			}
		}
		for i, name := range []string{t.Date.AM, t.Date.PM, "AM", "PM"} {
			if length := t.datePrefix(text, name); length > matched {
				matched, month, marker = length, 0, i%2
			}
		}
		tok := dateToken{}
		if matched != 0 {
			text = text[matched:]
			if marker >= 0 {
				if meridiem >= 0 || trim(text, true) != "" || len(tokens) == 0 {
					return 0, TypeMismatch
				}
				meridiem = marker
				// An absent local AM accepts the universal midnight spelling,
				// but does not make all other morning spellings valid (P4).
				universalAM = marker == 0 && t.Date.AM == ""
				break
			}
			tok.value, tok.month = month, true
		} else {
			value := uint32(0)
			for len(text) > 0 && text[0] >= '0' && text[0] <= '9' {
				value = (value*10 + uint32(text[0]-'0')) & 65535
				tok.digits++
				text = text[1:]
			}
			if tok.digits == 0 {
				return 0, TypeMismatch
			}
			tok.value = int(int16(value))
		}
		if len(tokens) == 6 {
			return 0, TypeMismatch
		}
		spaced := false
		rest := trim(text, true)
		if rest != text {
			spaced = true
			text = rest
		}
		if len(text) > 0 && strings.ContainsRune("/-.,:", rune(text[0])) {
			tok.separator = rune(text[0])
			text = trim(text[1:], true)
			if text == "" {
				return 0, TypeMismatch
			}
		} else if spaced {
			tok.separator = ' '
		}
		tokens = append(tokens, tok)
		if text != "" && tok.separator == 0 {
			// An AM/PM suffix may immediately follow the last time field.
			if len(tokens) < 2 {
				return 0, TypeMismatch
			}
		}
	}
	if len(tokens) == 0 {
		return 0, TypeMismatch
	}
	timeStart := -1
	timeCount := 0
	dotDate := strings.Contains(t.Date.ShortDate, ".")
	for i, tok := range tokens {
		if tok.separator == ':' || tok.separator == '.' && !dotDate {
			if timeStart < 0 {
				timeStart = i
			}
			if i != timeStart+timeCount {
				return 0, TypeMismatch
			}
			timeCount++
		}
	}
	seconds := 0
	if timeStart >= 0 {
		timeCount++
		if timeCount < 2 || timeCount > 3 || timeStart+timeCount > len(tokens) || timeStart != 0 && timeStart+timeCount != len(tokens) {
			return 0, TypeMismatch
		}
		if timeStart > 0 && tokens[timeStart-1].separator != ' ' || timeStart == 0 && timeCount < len(tokens) && tokens[timeCount-1].separator != ' ' {
			return 0, TypeMismatch
		}
		values := [3]int{}
		for i := range timeCount {
			tok := tokens[timeStart+i]
			if tok.month || tok.value < 0 || tok.digits > 2 {
				return 0, TypeMismatch
			}
			values[i] = tok.value
		}
		h, m, s := values[0], values[1], values[2]
		if meridiem >= 0 {
			if h < 1 || h > 12 || universalAM && h != 12 {
				return 0, TypeMismatch
			}
			h = h%12 + meridiem*12
		}
		if h > 23 || m > 59 || s > 59 {
			return 0, TypeMismatch
		}
		seconds = h*3600 + m*60 + s
		tokens = append(tokens[:timeStart], tokens[timeStart+timeCount:]...)
	} else if meridiem >= 0 {
		return 0, TypeMismatch
	}
	fraction := float64(seconds) / 86400
	if len(tokens) == 0 {
		return fraction, 0
	}
	for _, tok := range tokens {
		if tok.separator == ':' {
			return 0, TypeMismatch
		}
	}
	y, m, d := 0, 0, 0
	switch len(tokens) {
	case 2:
		a, b := tokens[0], tokens[1]
		aYear := !a.month && (a.value > 31 || a.digits >= 3)
		bYear := !b.month && (b.value > 31 || b.digits >= 3)
		if a.month {
			if bYear {
				y, m, d = b.value, a.value, 1
			} else {
				m, d = a.value, b.value
			}
		} else if b.month {
			if aYear {
				y, m, d = a.value, b.value, 1
			} else {
				d, m = a.value, b.value
			}
		} else if aYear {
			y, m, d = a.value, b.value, 1
		} else if bYear {
			y, m, d = b.value, a.value, 1
		} else {
			if dateOrder(t.Date.ShortDate) == 0 {
				m, d = a.value, b.value
			} else {
				d, m = a.value, b.value
			}
			if m > 12 {
				m, d = d, m
			}
		}
		if !aYear && !bYear {
			if currentYear == 0 {
				// A leap year allows every day that could be valid in any year.
				day := time.Date(2000, time.Month(m), d, 0, 0, 0, 0, time.UTC)
				if int(day.Month()) != m || day.Day() != d {
					return 0, TypeMismatch
				}
				return 0, DateNeedsYear
			}
			y = currentYear
		}
	case 3:
		a, b, c := tokens[0], tokens[1], tokens[2]
		switch {
		case a.month:
			m, d, y = a.value, b.value, c.value
		case b.month:
			if a.digits >= 3 {
				y, m, d = a.value, b.value, c.value
			} else {
				d, m, y = a.value, b.value, c.value
			}
		case c.month:
			y, d, m = a.value, b.value, c.value
		case a.digits >= 3 || dateOrder(t.Date.ShortDate) == 2:
			y, m, d = a.value, b.value, c.value
		case dateOrder(t.Date.ShortDate) == 0:
			m, d, y = a.value, b.value, c.value
		default:
			d, m, y = a.value, b.value, c.value
		}
		if !a.month && !b.month && !c.month && m > 12 {
			m, d = d, m
		}
	default:
		return 0, TypeMismatch
	}
	if y < 100 {
		y += int(t.Date.TwoDigitYearMax) / 100 * 100
		if y > int(t.Date.TwoDigitYearMax) {
			y -= 100
		}
	}
	if y < 100 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31 {
		return 0, TypeMismatch
	}
	day := time.Date(y, time.Month(m), d, 0, 0, 0, 0, time.UTC)
	if day.Day() != d || int(day.Month()) != m {
		return 0, TypeMismatch
	}
	days := float64((day.Unix() - dateEpoch) / 86400)
	if days < 0 {
		fraction = -fraction
	}
	return days + fraction, 0
}

// NLS orders: 0 = MDY, 1 = DMY, 2 = YMD. Ignore literals and weekday fields.
func dateOrder(pattern string) int {
	quote := false
	for i := 0; i < len(pattern); i++ {
		c := pattern[i]
		if c == '\'' {
			quote = !quote
		}
		if quote {
			continue
		}
		switch c {
		case 'M':
			return 0
		case 'd':
			start := i
			for i+1 < len(pattern) && pattern[i+1] == 'd' {
				i++
			}
			if i-start < 2 {
				return 1
			}
		case 'y':
			return 2
		}
	}
	return 0
}

func (t Table) ConvertDate(text string) (float64, Error) {
	return t.ConvertDateInYear(text, 0)
}

// ConvertDateInYear handles CDate's numeric fallback and supplies a reference
// year for conditional compilation, where the runtime clock is unavailable.
func (t Table) ConvertDateInYear(text string, year int) (float64, Error) {
	n, e := t.ParseDateInYear(text, year)
	if e == 0 || e == DateNeedsYear {
		return n, e
	}
	n, e = t.ParseDouble(text)
	if e != 0 || !ValidDate(n) {
		return 0, TypeMismatch
	}
	return n, 0
}
func (t Table) ParseDatePart(text string, timeOnly bool) (float64, Error) {
	if len(utf16.Encode([]rune(text))) > 128 {
		return 0, TypeMismatch
	}
	n, e := t.ParseDate(text)
	if e != 0 {
		return 0, e
	}
	if timeOnly {
		return float64(DateSeconds(n)) / 86400, 0
	}
	return math.Trunc(n), 0
}

func (t Table) FormatDate(n float64) (string, Error) {
	if t.Name == "iso" {
		return FormatDate(n)
	}
	if !ValidDate(n) {
		return "", Overflow
	}
	seconds := DateSeconds(n)
	d := time.Unix(dateEpoch+int64(math.Trunc(n))*86400+int64(seconds), 0).UTC()
	date := t.datePattern(d, t.Date.ShortDate, false)
	clock := t.datePattern(d, t.Date.TimeFormat, false)
	if math.Trunc(n) == 0 {
		return clock, 0
	}
	if seconds == 0 {
		return date, 0
	}
	return date + " " + clock, 0
}

// DatePicture uses VBA's VbDateTimeFormat values for its first five entries.
type DatePicture uint8

const (
	GeneralDatePicture DatePicture = iota
	LongDatePicture
	ShortDatePicture
	LongTimePicture
	ShortTimePicture
	MediumDatePicture
	MediumTimePicture
)

func NamedDatePicture(name string) (DatePicture, bool) {
	for i, picture := range [...]string{"general date", "long date", "short date", "long time", "short time", "medium date", "medium time"} {
		if asciiEqual(name, picture) {
			return DatePicture(i), true
		}
	}
	return 0, false
}

// FormatDatePicture is the Go counterpart of the runtime's Format date
// renderer. Its rounded seconds can carry into the next civil day.
func (t Table) FormatDatePicture(n float64, picture DatePicture) (string, Error) {
	day, seconds, e := formatDateParts(n)
	if e != 0 {
		return "", e
	}
	d := time.Unix(dateEpoch+day*86400+seconds, 0).UTC()
	switch picture {
	case GeneralDatePicture:
		if day == 0 {
			return t.datePattern(d, t.Date.TimeFormat, true), 0
		}
		date := t.datePattern(d, t.Date.ShortDate, true)
		if seconds == 0 {
			return date, 0
		}
		return date + " " + t.datePattern(d, t.Date.TimeFormat, true), 0
	case LongDatePicture:
		return t.datePattern(d, t.Date.LongDate, true), 0
	case ShortDatePicture:
		return t.datePattern(d, t.Date.ShortDate, true), 0
	case LongTimePicture:
		return t.datePattern(d, t.Date.TimeFormat, true), 0
	case ShortTimePicture:
		return t.datePattern(d, t.Date.ShortTime, true), 0
	case MediumDatePicture:
		return t.datePattern(d, t.Date.MediumDate, true), 0
	case MediumTimePicture:
		return t.datePattern(d, t.Date.MediumTime, true), 0
	}
	return "", 5
}

func formatDateParts(n float64) (day, seconds int64, code Error) {
	if !ValidDate(n) {
		return 0, 0, Overflow
	}
	whole := math.Trunc(n)
	day = int64(whole)
	seconds = int64(math.Floor(math.Abs(n-whole)*86400 + 0.5))
	if seconds == 86400 {
		day++
		seconds = 0
	}
	if !ValidDate(float64(day)) {
		return 0, 0, Overflow
	}
	return day, seconds, 0
}

func (t Table) datePattern(d time.Time, pattern string, formatMonth bool) string {
	var out strings.Builder
	quote := false
	genitive := false
	for i := 0; i < len(pattern); {
		c := pattern[i]
		if c == '\'' {
			quote = !quote
			i++
			continue
		}
		j := i + 1
		for j < len(pattern) && pattern[j] == c {
			j++
		}
		if !quote && c == 'd' && j-i <= 2 {
			genitive = true
		}
		i = j
	}
	quote = false
	for i := 0; i < len(pattern); {
		c := pattern[i]
		if c == '\'' {
			if i+1 < len(pattern) && pattern[i+1] == '\'' {
				out.WriteByte(c)
				i += 2
				continue
			}
			quote = !quote
			i++
			continue
		}
		if quote || !strings.ContainsRune("dMyHhmst", rune(c)) {
			out.WriteByte(c)
			i++
			continue
		}
		j := i + 1
		for j < len(pattern) && pattern[j] == c {
			j++
		}
		width := j - i
		number := 0
		word := ""
		switch c {
		case 'y':
			number = d.Year()
			if width == 2 {
				number %= 100
			}
		case 'M':
			number = int(d.Month())
			if width == 3 {
				word = t.Date.AbbreviatedMonths[number-1]
				if genitive {
					word = t.Date.AbbreviatedGenitiveMonths[number-1]
				}
			} else if width == 4 {
				word = t.Date.Months[number-1]
				if genitive {
					word = t.Date.GenitiveMonths[number-1]
				}
			}
		case 'd':
			number = d.Day()
			if width >= 3 {
				index := (int(d.Weekday()) + 6) % 7
				if width == 3 {
					word = t.Date.AbbreviatedDays[index]
				} else {
					word = t.Date.Days[index]
				}
			}
		case 'H':
			number = d.Hour()
		case 'h':
			number = d.Hour() % 12
			if number == 0 {
				number = 12
			}
		case 'm':
			number = d.Minute()
		case 's':
			number = d.Second()
		case 't':
			word = t.Date.AM
			if d.Hour() >= 12 {
				word = t.Date.PM
			}
			if width == 1 {
				r := []rune(word)
				if len(r) > 0 {
					word = string(r[0])
				}
			}
		}
		if c == 'M' && width == 3 && formatMonth {
			out.WriteString(strings.TrimSuffix(word, "."))
		} else if word != "" || c == 't' {
			out.WriteString(word)
		} else {
			text := strconv.Itoa(number)
			if width == 2 || c == 'y' && width == 4 {
				for len(text) < width {
					text = "0" + text
				}
			}
			out.WriteString(text)
		}
		i = j
	}
	return out.String()
}
