package preprocessor

import (
	"fmt"
	"math/big"
	"strings"

	"golang.org/x/text/collate"
	"golang.org/x/text/language"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/internal/vbalocale/localedata"
)

// Collator is mutable and belongs to one Process call. The table is immutable.
type localeRules struct {
	table         vbalocale.Table
	referenceYear int
	collator      *collate.Collator
}

func conditionalLocale(name string, tables []vbalocale.Table) (vbalocale.Table, language.Tag, error) {
	name = strings.TrimSpace(name)
	if name == "" {
		name = "iso"
	}
	if strings.EqualFold(name, "system") || strings.EqualFold(name, "inherit") {
		return vbalocale.Table{}, language.Und, fmt.Errorf("conditional expression locale %q must be fixed", name)
	}
	table, ok := vbalocale.Find(name, tables)
	if !ok {
		return vbalocale.Table{}, language.Und, fmt.Errorf("unsupported conditional expression locale %q", name)
	}
	if !localedata.ValidCollation(table.CollationLocale) {
		return vbalocale.Table{}, language.Und, fmt.Errorf("%s: unsupported collationLocale %q", table.Name, table.CollationLocale)
	}
	tag := language.Und
	if table.CollationLocale != "root" {
		tag = language.MustParse(table.CollationLocale)
	}
	return table, tag, nil
}

func localeOrDefault(locales []*localeRules) *localeRules {
	if len(locales) > 0 && locales[0] != nil {
		return locales[0]
	}
	return &localeRules{table: vbalocale.ISOTable(), referenceYear: 2000, collator: collate.New(language.Und, collate.IgnoreCase)}
}

func (l *localeRules) conversionError(code vbalocale.Error, target string) error {
	if code == 0 {
		return nil
	}
	if code == vbalocale.Overflow {
		return evalError(DiagnosticOverflow, "Conversion to %s overflows", target)
	}
	return evalError(DiagnosticTypeMismatch, "Cannot convert to %s for locale %s", target, l.table.Name)
}

func (l *localeRules) valueString(v Value) (string, error) {
	switch v.kind {
	case Nothing:
		return "", evalError(DiagnosticTypeMismatch, "Nothing has no default value")
	case Null:
		return "", evalError(DiagnosticTypeMismatch, "Invalid use of Null in string conversion")
	case Empty:
		return "", nil
	case Date:
		text, code := l.table.FormatDate(v.f)
		return text, l.conversionError(code, "String")
	case Boolean:
		return l.table.FormatBoolean(int16(v.i)), nil
	case Currency:
		return l.table.FormatFixed(vbalocale.DecimalValue{Coefficient: big.NewInt(v.i), Scale: 4}), nil
	case Single, Double:
		text, code := l.table.FormatFloat(v.f, v.kind == Single)
		return text, l.conversionError(code, "String")
	default:
		return v.String(), nil
	}
}
