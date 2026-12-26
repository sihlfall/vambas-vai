package preprocessor

import (
	"fmt"

	"sihlfall.ch/vambas-vai/internal/vbaformat"
)

// FormattingDialect extends the profile's conditional-compilation/width role.
// It does not infer semantics from Platform, pointer width or host settings.
func (p Profile) FormattingDialect() (vbaformat.Dialect, error) {
	switch p.Language {
	case VBA7, VBA6:
		return vbaformat.Vba, nil
	case VB6:
		return vbaformat.Vb6, nil
	}
	return vbaformat.Vba, fmt.Errorf("unknown formatting source language %d", p.Language)
}

// ResolveFormattingDialect is for compiler hosts assembling independently
// parsed modules. A single program cannot mix source languages, even when two
// selections currently share the Vba formatting rules.
func ResolveFormattingDialect(profiles []Profile) (vbaformat.Dialect, error) {
	dialect := vbaformat.Vba
	for i, profile := range profiles {
		resolved, err := profile.FormattingDialect()
		if err != nil {
			return vbaformat.Vba, err
		}
		if i > 0 && profile.Language != profiles[0].Language {
			return vbaformat.Vba, fmt.Errorf("conflicting source languages in formatting configuration")
		}
		dialect = resolved
	}
	return dialect, nil
}
