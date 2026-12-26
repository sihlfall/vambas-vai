package notebook

import (
	"context"
	"path/filepath"
	"strings"

	"sihlfall.ch/vambas-vai/compiler"
	"sihlfall.ch/vambas-vai/ls"
	"sihlfall.ch/vambas-vai/ls/lsconv"
	"sihlfall.ch/vambas-vai/lsp/lsproto"
)

type CellTokens struct {
	Legend lsproto.SemanticTokensLegend `json:"legend"`
	Tokens *lsproto.SemanticTokens      `json:"tokens"`
}

// SemanticTokens projects the draft cell into the accepted project, using the
// same language service and UTF-16 token encoding as the LSP server.
func (s *Session) SemanticTokens(ctx context.Context, text string) (CellTokens, error) {
	legend := ls.SemanticTokensLegend()
	empty := CellTokens{Legend: legend, Tokens: &lsproto.SemanticTokens{Data: []uint32{}}}
	if strings.TrimSpace(text) == "" || strings.EqualFold(strings.TrimSpace(text), "%reset") {
		return empty, nil
	}

	var sources []compiler.SourceFileInput
	file, draft := cellFile, text
	prefixBytes, headerLines := 0, 0
	if definition, ok := moduleDirective(text); ok {
		if !validModuleName(definition.name) {
			return empty, nil
		}
		modules, span, _, err := s.withDefinition(definition)
		if err != nil {
			return empty, nil
		}
		sources = sourceInputs(modules)
		file, draft = span.file, definition.text
		prefixBytes = span.start
		headerLines = 1
	} else {
		var span cellSpan
		sources, span, _ = statementInputs(s.active.modules, text)
		file, prefixBytes = span.file, span.start
	}

	// The language service resolves file URIs to absolute paths. These names
	// identify in-memory documents only.
	root, err := filepath.Abs(".vambas-notebook")
	if err != nil {
		return empty, err
	}
	for i := range sources {
		sources[i].FileName = filepath.Join(root, sources[i].FileName)
	}
	file = filepath.Join(root, file)
	host := analysisHost{compiler.NewProgram(compiler.ProgramOptions{ProjectName: projectName, Sources: sources})}
	lines := host.LSPLineMap(file)
	start, end := lines.Position(prefixBytes), lines.Position(prefixBytes+len(draft))
	service := ls.NewLanguageService(host)
	tokens, err := service.ProvideSemanticTokensRange(ctx, lsconv.FileNameToURI(file),
		lsproto.Range{Start: start, End: end}, legend)
	if err != nil {
		return empty, err
	}
	// The range excludes the wrapper. Only the first relative line needs to be
	// rebased to the notebook cell. All five-tuples retain their UTF-16 columns.
	if len(tokens.Data) != 0 {
		tokens.Data[0] = tokens.Data[0] - uint32(start.Line) + uint32(headerLines)
	}
	return CellTokens{Legend: legend, Tokens: tokens}, nil
}

type analysisHost struct {
	program *compiler.Program
}

func (h analysisHost) Program(ctx context.Context) (*compiler.Program, error) {
	return h.program, ctx.Err()
}

func (h analysisHost) ReadFile(name string) (string, bool) {
	file := h.program.SourceFile(name)
	if file == nil {
		return "", false
	}
	return file.Text, true
}

func (h analysisHost) LSPLineMap(name string) *lsconv.LineMap {
	text, _ := h.ReadFile(name)
	return lsconv.NewLineMap(text)
}
