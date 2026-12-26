package scanner

import (
	"unicode/utf8"

	"sihlfall.ch/vambas-vai/core"
	"sihlfall.ch/vambas-vai/identifiers"
)

// DesignerLine is a serialized designer record, not an executable VB statement.
// Text excludes a trailing comment and replaces explicit continuations with
// spaces, preserving byte offsets into Range and the original input.
type DesignerLine struct {
	Text  string
	Range core.TextRange
}

// RescanDesignerLine rescans from the current token's start to the end of its
// logical line. The caller must already have recognized a designer header.
// GUIDs, resource offsets and shortcuts have their own grammar; treating them
// as VB expressions would emit spurious lexical errors. The next Scan returns
// the terminating newline (or EOF). Strings and comments retain VB quoting rules.
func (s *ScannerState) RescanDesignerLine() DesignerLine {
	start := s.tokenStart
	s.pos = start
	var continuations []core.TextRange
	for s.char() >= 0 && !s.isLineBreak() {
		switch {
		case s.char() == '\'':
			end := s.pos
			s.scanComment(s.pos)
			return s.designerLine(start, end, continuations)
		case s.char() == '"':
			s.pos++
			for s.char() >= 0 && !s.isLineBreak() {
				if s.char() == '"' {
					s.pos++
					if s.char() != '"' {
						break
					}
				}
				_, width := utf8.DecodeRuneInString(s.Input[s.pos:])
				s.pos += width
			}
		case identifiers.IsWhitespace(s.char()):
			pos := s.pos
			if s.scanWhitespaceOrLineContinuation() {
				continuations = append(continuations, core.NewTextRange(pos, s.pos))
			}
		default:
			_, width := utf8.DecodeRuneInString(s.Input[s.pos:])
			s.pos += width
		}
	}
	return s.designerLine(start, s.pos, continuations)
}

func (s *ScannerState) designerLine(start, end int, continuations []core.TextRange) DesignerLine {
	text := s.Input[start:end]
	if len(continuations) != 0 {
		bytes := []byte(text)
		for _, span := range continuations {
			for i := span.Pos(); i < span.End(); i++ {
				bytes[i-start] = ' '
			}
		}
		text = string(bytes)
	}
	return DesignerLine{Text: text, Range: core.NewTextRange(start, end)}
}
