package preprocessor

import "flag"

type definitionsFlag []string

func (f *definitionsFlag) String() string         { return "" }
func (f *definitionsFlag) Set(value string) error { *f = append(*f, value); return nil }

// RegisterFlags keeps both native CLI tools' option spelling and defaults equal.
// Read the returned settings after FlagSet.Parse completes.
func RegisterFlags(flags *flag.FlagSet) *Settings {
	settings := &Settings{}
	flags.StringVar(&settings.Locale, "cc-locale", "iso", "conditional expression locale: iso (default), invariant, a built-in or compile-in name")
	flags.IntVar(&settings.DateReferenceYear, "date-reference-year", 2000, "year used by yearless conditional date literals and CDate strings")
	flags.StringVar(&settings.Profile, "profile", "auto", "conditional compilation profile: auto, windows-vba7-32, windows-vba7-64, windows-vba6-32, windows-vb6-32, mac-vba7-64")
	flags.Var((*definitionsFlag)(&settings.Defines), "define", "project conditional constant Name=expression (repeatable; overrides CondComp)")
	return settings
}
