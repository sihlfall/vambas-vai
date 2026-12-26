package vbalocale

import (
	"embed"
	"encoding/json"
	"strings"

	"sihlfall.ch/vambas-vai/internal/vbalocale/localedata"
)

// Table contains the numeric, Boolean and Date data used by the conversion twins.
// The same definition generates runtime/layer_00/locale_data.h.
// DateTable is stored by value so compiler snapshots own every setting.
type DateTable struct {
	ShortDate                 string     `json:"shortDate"`
	LongDate                  string     `json:"longDate"`
	MediumDate                string     `json:"mediumDate"`
	TimeFormat                string     `json:"timeFormat"`
	MediumTime                string     `json:"mediumTime"`
	ShortTime                 string     `json:"shortTime"`
	DateSeparator             string     `json:"dateSeparator"`
	TimeSeparator             string     `json:"timeSeparator"`
	AM                        string     `json:"am"`
	PM                        string     `json:"pm"`
	Months                    [12]string `json:"months"`
	AbbreviatedMonths         [12]string `json:"abbreviatedMonths"`
	GenitiveMonths            [12]string `json:"genitiveMonths"`
	AbbreviatedGenitiveMonths [12]string `json:"abbreviatedGenitiveMonths"`
	Days                      [7]string  `json:"days"`
	AbbreviatedDays           [7]string  `json:"abbreviatedDays"`
	FirstDayOfWeek            uint8      `json:"firstDayOfWeek"`
	FirstWeekOfYear           uint8      `json:"firstWeekOfYear"`
	TwoDigitYearMax           uint16     `json:"twoDigitYearMax"`
	EmulateVbaWeekNumberBug   bool       `json:"emulateVbaWeekNumberBug"`
}

type PercentTable struct {
	Symbol         string `json:"symbol"`
	Decimal        string `json:"decimal"`
	Group          string `json:"group"`
	Grouping       string `json:"grouping"`
	GroupDigits    bool   `json:"groupDigits"`
	LeadingZero    bool   `json:"leadingZero"`
	NegativeFormat uint8  `json:"negativeFormat"`
	Digits         uint8  `json:"digits"`
}

type Table struct {
	Date                   DateTable    `json:"date"`
	Percent                PercentTable `json:"percent"`
	Name                   string       `json:"name"`
	CollationLocale        string       `json:"collationLocale"`
	LCID                   uint32       `json:"lcid,omitempty"`
	Group                  string       `json:"group,omitempty"`
	Grouping               string       `json:"grouping,omitempty"`
	GroupDigits            bool         `json:"groupDigits"`
	CurrencySymbol         string       `json:"currencySymbol,omitempty"`
	CurrencyDecimal        string       `json:"currencyDecimal,omitempty"`
	CurrencyGroup          string       `json:"currencyGroup,omitempty"`
	CurrencyGrouping       string       `json:"currencyGrouping,omitempty"`
	NegativeFormat         uint8        `json:"negativeFormat,omitempty"`
	LeadingZero            bool         `json:"leadingZero,omitempty"`
	Digits                 uint8        `json:"digits,omitempty"`
	CurrencyPositiveFormat uint8        `json:"currencyPositiveFormat,omitempty"`
	CurrencyNegativeFormat uint8        `json:"currencyNegativeFormat,omitempty"`
	CurrencyDigits         uint8        `json:"currencyDigits,omitempty"`
	CurrencyGroupDigits    bool         `json:"currencyGroupDigits"`
	CurrencyLeadingZero    bool         `json:"currencyLeadingZero"`
	Decimal                string       `json:"decimal"`
	Negative               string       `json:"negative"`
	True                   string       `json:"true"`
	False                  string       `json:"false"`
	SingleDigits           int          `json:"singleDigits"`
	DoubleDigits           int          `json:"doubleDigits"`
}

//go:embed iso.json
var data embed.FS

var isoTable = readISO()

func ISOTable() Table { return isoTable }

func readISO() Table {
	var table Table
	b, err := data.ReadFile("iso.json")
	if err == nil {
		err = json.Unmarshal(b, &table)
	}
	if err != nil {
		panic(err)
	}
	return table
}

//go:embed named.json
var namedJSON []byte

var namedTables = readNamed()

func readNamed() []Table {
	var tables []Table
	if err := json.Unmarshal(namedJSON, &tables); err != nil {
		panic(err)
	}
	return tables
}

func Builtins() []Table { return append([]Table{ISOTable()}, namedTables...) }

func Lookup(name string) (Table, bool) {
	if asciiEqual(isoTable.Name, name) {
		return isoTable, true
	}
	for _, t := range namedTables {
		if asciiEqual(t.Name, name) {
			return t, true
		}
	}
	return Table{}, false
}

func FromDefinition(d localedata.Definition) Table {
	n, c, p, b := d.Number, d.Currency, d.Percent, d.Boolean
	return Table{
		Name: d.Name, CollationLocale: d.CollationLocale, LCID: d.LCID, Date: dateTable(d.Date), Decimal: n.DecimalSeparator, Negative: n.NegativeSign,
		Group: *n.GroupSeparator, Grouping: n.Grouping, NegativeFormat: *n.NegativeFormat,
		GroupDigits: *n.GroupDigits, LeadingZero: *n.LeadingZero, Digits: *n.Digits,
		CurrencySymbol: c.Symbol, CurrencyDecimal: c.DecimalSeparator, CurrencyGroup: *c.GroupSeparator,
		CurrencyGrouping: c.Grouping, CurrencyPositiveFormat: *c.PositiveFormat,
		CurrencyNegativeFormat: *c.NegativeFormat, CurrencyDigits: *c.Digits,
		CurrencyGroupDigits: *c.GroupDigits, CurrencyLeadingZero: *c.LeadingZero,
		Percent: PercentTable{Symbol: p.Symbol, Decimal: p.DecimalSeparator, Group: *p.GroupSeparator,
			Grouping: p.Grouping, GroupDigits: *p.GroupDigits, LeadingZero: *p.LeadingZero,
			NegativeFormat: *p.NegativeFormat, Digits: *p.Digits},
		True: b.True, False: b.False, SingleDigits: 7, DoubleDigits: 15,
	}
}

// Symbol is the runtime ABI symbol for a built-in locale identity.
// Compiler-owned custom tables use private LLVM symbols instead.
func Symbol(name string) string {
	var out strings.Builder
	out.WriteString("vbv_locale_")
	for _, c := range []byte(name) {
		switch c {
		case '-':
			out.WriteString("_h")
		case '_':
			out.WriteString("_u")
		default:
			out.WriteByte(c)
		}
	}
	return out.String()
}

func (t Table) Definition() localedata.Definition {
	return localedata.Definition{
		SchemaVersion: 3, Date: t.Date.definition(), Name: t.Name, CollationLocale: t.CollationLocale, LCID: t.LCID,
		Number:   &localedata.Number{DecimalSeparator: t.Decimal, GroupSeparator: &t.Group, Grouping: t.Grouping, GroupDigits: &t.GroupDigits, NegativeSign: t.Negative, NegativeFormat: &t.NegativeFormat, LeadingZero: &t.LeadingZero, Digits: &t.Digits},
		Currency: &localedata.Currency{Symbol: t.CurrencySymbol, DecimalSeparator: t.CurrencyDecimal, GroupSeparator: &t.CurrencyGroup, Grouping: t.CurrencyGrouping, GroupDigits: &t.CurrencyGroupDigits, LeadingZero: &t.CurrencyLeadingZero, PositiveFormat: &t.CurrencyPositiveFormat, NegativeFormat: &t.CurrencyNegativeFormat, Digits: &t.CurrencyDigits},
		Percent: &localedata.Percent{Symbol: t.Percent.Symbol, DecimalSeparator: t.Percent.Decimal,
			GroupSeparator: &t.Percent.Group, Grouping: t.Percent.Grouping, GroupDigits: &t.Percent.GroupDigits,
			LeadingZero: &t.Percent.LeadingZero, NegativeFormat: &t.Percent.NegativeFormat, Digits: &t.Percent.Digits},
		Boolean: &localedata.Boolean{True: t.True, False: t.False},
	}
}

func dateTable(d *localedata.Date) DateTable {
	return DateTable{ShortDate: d.ShortDate, LongDate: d.LongDate, TimeFormat: d.TimeFormat,
		MediumDate: d.MediumDate, MediumTime: d.MediumTime, ShortTime: d.ShortTime,
		DateSeparator: *d.DateSeparator, TimeSeparator: *d.TimeSeparator, EmulateVbaWeekNumberBug: *d.EmulateVbaWeekNumberBug,
		AM: d.AM, PM: d.PM, Months: [12]string(d.Months), AbbreviatedMonths: [12]string(d.AbbreviatedMonths),
		GenitiveMonths: [12]string(d.GenitiveMonths), AbbreviatedGenitiveMonths: [12]string(d.AbbreviatedGenitiveMonths),
		Days: [7]string(d.Days), AbbreviatedDays: [7]string(d.AbbreviatedDays),
		FirstDayOfWeek: *d.FirstDayOfWeek, FirstWeekOfYear: *d.FirstWeekOfYear, TwoDigitYearMax: *d.TwoDigitYearMax}
}
func (d DateTable) definition() *localedata.Date {
	return &localedata.Date{ShortDate: d.ShortDate, LongDate: d.LongDate, TimeFormat: d.TimeFormat,
		MediumDate: d.MediumDate, MediumTime: d.MediumTime, ShortTime: d.ShortTime,
		DateSeparator: &d.DateSeparator, TimeSeparator: &d.TimeSeparator, EmulateVbaWeekNumberBug: &d.EmulateVbaWeekNumberBug,
		AM: d.AM, PM: d.PM, Months: d.Months[:], AbbreviatedMonths: d.AbbreviatedMonths[:],
		GenitiveMonths: d.GenitiveMonths[:], AbbreviatedGenitiveMonths: d.AbbreviatedGenitiveMonths[:],
		Days: d.Days[:], AbbreviatedDays: d.AbbreviatedDays[:],
		FirstDayOfWeek: &d.FirstDayOfWeek, FirstWeekOfYear: &d.FirstWeekOfYear, TwoDigitYearMax: &d.TwoDigitYearMax}
}
