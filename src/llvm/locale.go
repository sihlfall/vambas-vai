package llvm

import (
	"fmt"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/ir"
)

const localeLLVMType = "{ptr,i32,ptr,ptr,ptr,ptr,i8,i8,ptr,ptr,ptr,ptr,ptr,ptr,i8,i8,i8,i8,i8,i8,i8,ptr,ptr,ptr,ptr,ptr,[12 x ptr],[12 x ptr],[12 x ptr],[12 x ptr],[7 x ptr],[7 x ptr],i8,i8,i16,ptr,i8,i8,i8,i8,ptr,ptr,ptr,ptr,i8,i8,i8,i8,ptr,ptr,ptr,ptr,ptr}"

// locale consumes the verified static attribute. Private COM frames receive
// their marshalling locale from the caller instead of choosing a source locale.
func (f *function) locale(in ir.Instruction) string {
	switch in.Locale.Kind {
	case ir.LocaleCaller:
		return "ptr %conversion_locale"
	case ir.LocaleFixed:
		return "ptr " + f.module.localeSymbol(in.Locale.Name)
	case ir.LocaleSystem:
		f.module.intrinsics["vbv_locale_system"] = "@vbv_locale_system = external global ptr"
		name := fmt.Sprintf("%%locale%d", in.ID)
		f.line("%s = load ptr, ptr @vbv_locale_system, align %d", name, f.module.target.pointerBits/8)
		return "ptr " + name
	}
	panic(fmt.Sprintf("missing verified LocaleRef on %s", in.Op))
}

func (m *module) localeSymbol(name string) string {
	if t, ok := vbalocale.Lookup(name); ok {
		symbol := vbalocale.Symbol(t.Name)
		m.intrinsics[symbol] = "@" + symbol + " = external constant " + localeLLVMType
		return "@" + symbol
	}
	for i, t := range m.program.Locales {
		if strings.EqualFold(t.Name, name) {
			return fmt.Sprintf("@vba.locale.custom.%d", i)
		}
	}
	panic(fmt.Sprintf("unknown verified locale %q", name))
}

func (m *module) localeWide(text string) string {
	units := utf16.Encode([]rune(text))
	symbol := fmt.Sprintf("@vba.locale.text.%d", len(m.literals))
	values := make([]string, 0, len(units)+1)
	for _, u := range units {
		values = append(values, fmt.Sprintf("i16 %d", u))
	}
	values = append(values, "i16 0")
	m.literals = append(m.literals, fmt.Sprintf("%s = private constant [%d x i16] [%s], align 2", symbol, len(values), strings.Join(values, ", ")))
	return symbol
}

func (m *module) localeDefinitions() {
	for _, t := range m.program.Locales {
		values := []string{"ptr " + m.cstring(t.Name), fmt.Sprintf("i32 %d", t.LCID)}
		for _, s := range []string{t.Decimal, t.Negative, t.True, t.False} {
			values = append(values, "ptr "+m.localeWide(s))
		}
		values = append(values, fmt.Sprintf("i8 %d", t.SingleDigits), fmt.Sprintf("i8 %d", t.DoubleDigits))
		for _, s := range []string{t.Group, t.CurrencySymbol, t.CurrencyDecimal, t.CurrencyGroup} {
			values = append(values, "ptr "+m.localeWide(s))
		}
		values = append(values, "ptr "+m.cstring(t.Grouping), "ptr "+m.cstring(t.CurrencyGrouping))
		leading := uint8(0)
		if t.LeadingZero {
			leading = 1
		}
		for _, n := range []uint8{t.NegativeFormat, leading, t.Digits, t.CurrencyPositiveFormat, t.CurrencyNegativeFormat, t.CurrencyDigits, 0} {
			values = append(values, fmt.Sprintf("i8 %d", n))
		}

		for _, text := range []string{t.Date.ShortDate, t.Date.LongDate, t.Date.TimeFormat, t.Date.AM, t.Date.PM} {
			values = append(values, "ptr "+m.localeWide(text))
		}
		for _, names := range [][]string{t.Date.Months[:], t.Date.AbbreviatedMonths[:], t.Date.GenitiveMonths[:], t.Date.AbbreviatedGenitiveMonths[:], t.Date.Days[:], t.Date.AbbreviatedDays[:]} {
			pointers := []string{}
			for _, name := range names {
				pointers = append(pointers, "ptr "+m.localeWide(name))
			}
			values = append(values, fmt.Sprintf("[%d x ptr] [%s]", len(names), strings.Join(pointers, ", ")))
		}
		values = append(values, fmt.Sprintf("i8 %d", t.Date.FirstDayOfWeek), fmt.Sprintf("i8 %d", t.Date.FirstWeekOfYear), fmt.Sprintf("i16 %d", t.Date.TwoDigitYearMax))
		values = append(values, "ptr "+m.cstring(t.CollationLocale))
		for _, flag := range []bool{t.GroupDigits, t.CurrencyGroupDigits, t.CurrencyLeadingZero, t.Date.EmulateVbaWeekNumberBug} {
			values = append(values, fmt.Sprintf("i8 %d", localeBool(flag)))
		}
		for _, text := range []string{t.Percent.Symbol, t.Percent.Decimal, t.Percent.Group} {
			values = append(values, "ptr "+m.localeWide(text))
		}
		values = append(values, "ptr "+m.cstring(t.Percent.Grouping))
		for _, n := range []uint8{localeBool(t.Percent.GroupDigits), localeBool(t.Percent.LeadingZero), t.Percent.NegativeFormat, t.Percent.Digits} {
			values = append(values, fmt.Sprintf("i8 %d", n))
		}
		for _, text := range []string{t.Date.MediumDate, t.Date.MediumTime, t.Date.ShortTime, t.Date.DateSeparator, t.Date.TimeSeparator} {
			values = append(values, "ptr "+m.localeWide(text))
		}
		m.literals = append(m.literals, fmt.Sprintf("%s = private constant %s {%s}", m.localeSymbol(t.Name), localeLLVMType, strings.Join(values, ", ")))
	}
	fixed := "null"
	if m.program.Locale.Kind == ir.LocaleFixed {
		fixed = m.localeSymbol(m.program.Locale.Name)
	}
	if fixed == "null" && len(m.program.Locales) == 0 {
		return
	}
	custom := "null"
	if len(m.program.Locales) != 0 {
		values := []string{}
		for _, t := range m.program.Locales {
			values = append(values, "ptr "+m.localeSymbol(t.Name))
		}
		m.literals = append(m.literals, fmt.Sprintf("@vba.locale.custom = private constant [%d x ptr] [%s]", len(values), strings.Join(values, ", ")))
		custom = "@vba.locale.custom"
	}
	m.literals = append(m.literals, fmt.Sprintf("@vbv_locale_program = global {ptr,ptr,i32} {ptr %s, ptr %s, i32 %d}", fixed, custom, len(m.program.Locales)))
}

func localeBool(value bool) uint8 {
	if value {
		return 1
	}
	return 0
}
