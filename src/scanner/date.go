package scanner

import (
	"unicode/utf8"

	"sihlfall.ch/vambas-vai/ast"
)

// ReScanDateLiteral reclassifies a just-scanned # in expression position.
// Ordinary Scan keeps # separate for file numbers, type characters, and
// directives. Recovery never consumes the physical line after an unclosed date.
func (s *ScannerState) ReScanDateLiteral() ast.Kind {
	start := s.tokenStart + 1
	for s.char() >= 0 && !s.isLineBreak() && s.char() != '#' {
		_, width := utf8.DecodeRuneInString(s.Input[s.pos:])
		s.pos += width
	}
	s.TokenValue = s.Input[start:s.pos]
	if s.char() == '#' {
		s.pos++
	} else {
		s.tokenFlags |= ast.TokenFlagsUnterminated
		s.errorAt(ast.DiagnosticUnterminatedDate, s.tokenStart, s.pos-s.tokenStart, "Unterminated date literal")
	}
	return ast.KindDateLiteral
}
