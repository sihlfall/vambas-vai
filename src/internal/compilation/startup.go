package compilation

import (
	"fmt"
	"path/filepath"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/compiler"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/project"
	"sihlfall.ch/vambas-vai/scanner"
)

// Use ordinary checked VB for form startup, including the lazy default instance
// and its native event loop. No special receiver ABI is needed in the backend.
func startupProgram(config project.Config, p *compiler.Program) (*compiler.Program, string, error) {
	if config.Startup == "" || config.Startup == "(None)" {
		return nil, "", fmt.Errorf("-startup requires a .vbp Startup form or Sub Main")
	}
	if identifiers.Equal(config.Startup, "Sub Main") {
		entry := ""
		for _, file := range p.SourceFiles() {
			if file.ModuleKind != ast.ModuleKindStandard || file.ReferenceLibrary != "" || file.Fixture {
				continue
			}
			for _, node := range file.FunctionDeclarations.Nodes {
				d := node.AsFunctionDeclaration()
				if node.Kind == ast.KindSubDeclaration && identifiers.Equal(d.Name().AsIdentifier().Text, "Main") && len(d.Parameters.Nodes) == 0 {
					if entry != "" {
						return nil, "", fmt.Errorf("Startup Sub Main is ambiguous")
					}
					entry = file.ModuleName + ".Main"
				}
			}
		}
		if entry == "" {
			return nil, "", fmt.Errorf("Startup Sub Main requires one parameterless standard-module Sub Main")
		}
		return p, entry, nil
	}
	form := p.Module(config.Startup)
	if form == nil || !form.NativeForm || form.ReferenceLibrary != "" {
		return nil, "", fmt.Errorf("Startup %q is not a supported native form", config.Startup)
	}
	for _, qualifier := range []string{config.Name, form.ModuleName} {
		scan := scanner.ScannerState{Input: qualifier}
		if scan.Scan(scanner.ScanFlagNone) != ast.KindIdentifier || scan.TokenEnd() != len(qualifier) {
			return nil, "", fmt.Errorf("-startup requires plain identifier project and form names: %q", qualifier)
		}
	}
	name := "VambasStartup"
	for index := 1; p.Module(name) != nil || identifiers.Equal(name, config.Name); index++ {
		name = fmt.Sprintf("VambasStartup%d", index)
	}
	sources := append([]compiler.SourceFileInput(nil), config.Sources...)
	for i := range sources {
		sources[i].Text = p.SourceFile(sources[i].FileName).Text
	}
	sources = append(sources, compiler.SourceFileInput{FileName: filepath.Join(config.Root, ".vambas", name+".bas"), ModuleName: name,
		Text: "Option Explicit\nPublic Sub Main()\n" + config.Name + "." + form.ModuleName + ".Show 1\nEnd Sub\n"})
	return compiler.NewProgram(compiler.ProgramOptions{Application: config.Application, ConversionLocale: config.ConversionLocale, ProjectName: config.Name, Sources: sources, References: config.ReferenceLibraries,
		ConditionalCompilation: config.ConditionalCompilation, ObjectFixtures: config.ObjectFixtures}), name + ".Main", nil
}
