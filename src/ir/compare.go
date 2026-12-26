package ir

type CompareMode uint8

const (
	CompareBinary CompareMode = iota
	CompareText
	CompareDatabase
)

func (m CompareMode) String() string {
	switch m {
	case CompareBinary:
		return "Binary"
	case CompareText:
		return "Text"
	case CompareDatabase:
		return "Database"
	default:
		return "Invalid"
	}
}

// CompareOption preserves one module's explicit Option Compare directive.
// Source.FileName identifies the module, including modules without procedures.
// The source points to the directive so backend diagnostics retain its location.
type CompareOption struct {
	Mode   CompareMode
	Source Source
}

// ComparisonMode returns the mode for operations originating in fileName.
// A verified program has at most one explicit directive for each source file.
func (p *Program) ComparisonMode(fileName string) CompareMode {
	for _, option := range p.CompareOptions {
		if option.Source.FileName == fileName {
			return option.Mode
		}
	}
	return CompareBinary
}
