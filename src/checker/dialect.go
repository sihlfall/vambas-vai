package checker

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/internal/vbaformat"
	"sihlfall.ch/vambas-vai/preprocessor"
)

const DiagnosticFormattingConfiguration DiagnosticCode = "invalid-formatting-configuration"

func (c *Checker) resolveFormattingDialect(host Host) {
	var profiles []preprocessor.Profile
	var failure error
	for _, file := range c.files {
		if file.ConditionalCompilation == nil {
			continue
		}
		profile, err := preprocessor.ParseProfile(file.ConditionalCompilation.Profile)
		if err != nil {
			// Preserve the parser's existing configuration diagnostic, if any.
			if !file.ConditionalCompilation.HasErrors {
				failure = err
			}
			continue
		}
		profiles = append(profiles, profile)
	}
	dialect, err := preprocessor.ResolveFormattingDialect(profiles)
	if err != nil {
		failure = err
	}
	if configured, ok := host.(interface{ FormattingDialect() vbaformat.Dialect }); ok {
		resolved := configured.FormattingDialect()
		if !resolved.Valid() || len(profiles) > 0 && resolved != dialect {
			failure = fmt.Errorf("conflicting program and module formatting dialects")
		}
		dialect = resolved
	}
	if failure != nil {
		var file *ast.SourceFile
		if len(c.files) > 0 {
			file = c.files[0]
		}
		c.diagnostics = append(c.diagnostics, Diagnostic{Diagnostic: ast.Diagnostic{
			File: file, Code: DiagnosticFormattingConfiguration, Message: failure.Error(),
		}})
		return
	}
	c.formattingDialect = dialect
}
