// Package compiler owns immutable VBA project snapshots. A Program collects
// source modules and binds them against a complete project declaration scope.
package compiler

import (
	"fmt"
	"path"
	"strings"
	"sync"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/binder"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/fixture"
	"sihlfall.ch/vambas-vai/internal/vbaformat"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/parser"
	"sihlfall.ch/vambas-vai/preprocessor"
	"sihlfall.ch/vambas-vai/typelib"
)

type SourceFileInput struct {
	Fixture          bool // Fixture dependencies expose members through qualified module names.
	Interactive      bool // Allow variables, constants and Type declarations after procedures.
	FileName         string
	Text             string
	ModuleName       string         // Overrides VB_Name; otherwise the filename supplies a fallback.
	ModuleKind       ast.ModuleKind // Unspecified uses a class export header, then .cls/.frm, otherwise standard.
	ReferenceLibrary string         // Reference namespace for library source compiled with the program.
}

// ConversionLocaleSettings configures native conversion selection independently of #If.
type ConversionLocaleSettings = vbalocale.Settings

type ProgramOptions struct {
	Application            *ApplicationMetadata
	ControlProject         bool // A Type=Control project can host controls through its OCX.
	ConversionLocale       ConversionLocaleSettings
	ObjectFixtures         []fixture.Binding
	ConditionalCompilation preprocessor.Options
	ProjectName            string
	Sources                []SourceFileInput
	References             []typelib.Library
}

type Program struct {
	application          ApplicationMetadata
	formattingDialect    vbaformat.Dialect
	conversionLocale     vbalocale.Settings
	objectFixtures       []fixture.Binding
	nativeObjectFixtures []fixture.Binding
	name                 string
	files                []*ast.SourceFile
	filesByName          map[string]*ast.SourceFile
	symbol               *ast.Symbol
	checkerOnce          sync.Once
	checker              *checker.Checker
	references           map[string]referenceProjection
	oleFont              string // The StdFont of a referenced stdole on Windows, or "".
}

// NewProgram parses fresh trees, declares every module, then binds bodies. Like
// typescript-go's Program it owns the file set and shared name scope. VBA has no
// imports: module kind and host identity come from input metadata or source
// exports. Rebuild after edits; neither syntax nor the program's symbol tables
// may be mutated by callers.
func NewProgram(options ProgramOptions) *Program {
	p := &Program{conversionLocale: options.ConversionLocale, objectFixtures: append([]fixture.Binding(nil), options.ObjectFixtures...), name: options.ProjectName, filesByName: make(map[string]*ast.SourceFile), references: make(map[string]referenceProjection)}
	// Invalid profiles retain their ordinary parse diagnostics. Every source
	// and generated module receives this same immutable profile below.
	p.formattingDialect, _ = options.ConditionalCompilation.Profile.FormattingDialect()
	if p.name == "" {
		p.name = "Project"
	}
	p.application = ApplicationMetadata{Title: p.name, Major: 1}
	if options.Application != nil {
		p.application = *options.Application
		if p.application.Title == "" {
			p.application.Title = p.name
		}
	}
	inputs := append([]SourceFileInput(nil), options.Sources...)
	referenceNamespaces := make(map[string]string)
	stdoleClasses := make(map[string]bool)
	var referenceErrors []string
	loaded, localeError := options.ConversionLocale.Load()
	if localeError == nil {
		p.conversionLocale = loaded
		options.ConditionalCompilation.LocaleTables = loaded.Tables
	}
	var libraries []typelib.Library
	for _, library := range options.References {
		library = typelib.Clone(library)
		if err := library.Validate(); err != nil {
			referenceErrors = append(referenceErrors, err.Error())
			continue
		}
		libraries = append(libraries, library)
	}
	typeNames := referenceTypeNames(libraries)
	for _, library := range libraries {
		files, metadata := referenceSources(library, typeNames)
		stdole := typelib.EqualGUID(library.GUID, stdoleLibraryGUID)
		if stdole && options.ConditionalCompilation.Profile.Platform == preprocessor.Windows {
			for _, t := range library.Types {
				if t.Creatable && isStdFont(library, t) {
					guid, _ := typelib.GUIDBytes(t.GUID)
					p.oleFont = typeNames[referenceTypeIdentity{library.Identity(), guid}]
					break
				}
			}
		}
		for _, file := range files {
			referenceNamespaces[file.FileName] = library.Name
			if stdole && file.ModuleKind.IsClass() {
				stdoleClasses[ast.SymbolNameKey(file.ModuleName)] = true
			}
		}
		inputs = append(inputs, files...)
		for name, entry := range metadata {
			if _, ok := p.references[name]; ok {
				referenceErrors = append(referenceErrors, "duplicate reference library "+library.Name)
			}
			p.references[name] = entry
		}
	}
	for i, input := range inputs {
		parse := parser.ParseSourceFileWithOptions
		if input.Interactive {
			parse = parser.ParseInteractiveSourceFile
		}
		file := parse(input.Text, options.ConditionalCompilation).AsSourceFile()
		file.FileName = input.FileName
		file.Fixture = input.Fixture
		file.ReferenceLibrary, file.ImportedCOM = referenceNamespaces[input.FileName]
		file.ImportedDispatch = p.references[input.FileName].dispatch
		file.ImportedTypeAlias = p.references[input.FileName].alias
		// A library can declare IUnknown again, as shell32.dll does. It is the
		// built-in type, unless the name is qualified.
		file.QualifiedReferenceOnly = typelib.EqualGUID(p.references[input.FileName].IID, "00000000-0000-0000-c000-000000000046")
		if file.ReferenceLibrary == "" {
			file.ReferenceLibrary = input.ReferenceLibrary
		}
		if file.FileName == "" {
			file.FileName = fmt.Sprintf("Module%d.bas", i+1)
		}
		parsedKind := file.ModuleKind
		if input.ModuleKind != ast.ModuleKindUnspecified {
			file.ModuleKind = input.ModuleKind
		}
		if file.ModuleKind == ast.ModuleKindUnspecified {
			switch strings.ToLower(path.Ext(fileKey(file.FileName))) {
			case ".cls":
				file.ModuleKind = ast.ModuleKindClass
			case ".frm":
				file.ModuleKind = ast.ModuleKindUserForm
			case ".ctl":
				file.ModuleKind = ast.ModuleKindUserControl
			case ".pag":
				file.ModuleKind = ast.ModuleKindPropertyPage
			default:
				file.ModuleKind = ast.ModuleKindStandard
			}
		}
		if file.ModuleKind.IsControlComponent() && parsedKind != file.ModuleKind {
			file.BindDiagnostics = append(file.BindDiagnostics, ast.BindingDiagnostic{
				File: file, Node: file.AsNode(), Loc: file.Loc, Code: ast.BindingInvalidModule,
				Message: "The designer root does not match the UserControl or PropertyPage source kind",
			})
		}
		if input.ModuleName != "" {
			file.ModuleName = input.ModuleName
		}
		if file.ModuleName == "" {
			base := path.Base(strings.ReplaceAll(file.FileName, `\`, "/"))
			file.ModuleName = strings.TrimSuffix(base, path.Ext(base))
		}
		if file.ModuleKind == ast.ModuleKindDocument || file.ModuleKind == ast.ModuleKindUserForm {
			file.PredeclaredID = true // Host components have a default instance.
		}
		key := fileKey(file.FileName)
		if previous := p.filesByName[key]; previous != nil {
			file.BindDiagnostics = append(file.BindDiagnostics, ast.BindingDiagnostic{
				File: file, RelatedFile: previous, Node: file.AsNode(), RelatedNode: previous.AsNode(),
				Loc: file.Loc, RelatedLoc: previous.Loc, Code: ast.BindingDuplicateFile,
				Message: fmt.Sprintf("Duplicate source filename %q", file.FileName),
			})
		} else {
			p.filesByName[key] = file
		}
		p.files = append(p.files, file)
	}
	if len(referenceErrors) > 0 || localeError != nil {
		if len(p.files) == 0 {
			p.files = append(p.files, parser.ParseSourceFileWithOptions("", options.ConditionalCompilation).AsSourceFile())
		}
		if localeError != nil {
			p.files[0].BindDiagnostics = append(p.files[0].BindDiagnostics, ast.BindingDiagnostic{File: p.files[0], Node: p.files[0].AsNode(), Code: ast.BindingInvalidModule, Message: "Invalid conversion locale configuration: " + localeError.Error()})
		}
		for _, message := range referenceErrors {
			p.files[0].BindDiagnostics = append(p.files[0].BindDiagnostics, ast.BindingDiagnostic{File: p.files[0], Node: p.files[0].AsNode(), Code: ast.BindingInvalidModule, Message: "Invalid COM reference: " + message})
		}
	}
	local := p.localUserControls()
	arrays := make(map[string]controlArrayElement)
	hasForms := p.expandForms(options.ConditionalCompilation, local, arrays)
	hasPages := p.expandPropertyPages(options.ConditionalCompilation, local)
	if hasForms || hasPages {
		for _, module := range formLibrary {
			p.addVBLibraryModule(module.file, module.kind, options.ConditionalCompilation)
		}
	}
	hostNestedUserControls(local)
	p.expandUserControls(options.ConditionalCompilation, options.ControlProject, local, arrays, hasForms || hasPages)
	p.addControlArrays(options.ConditionalCompilation, arrays)
	p.expandNativeLibraries(options.ConditionalCompilation, options.Application != nil, stdoleClasses)
	// Every input is parsed into a new, unpublished tree, satisfying BindProject's
	// ownership contract even when two input texts or filenames are identical.
	var err error
	p.symbol, err = binder.BindProject(p.name, p.files)
	if err != nil {
		panic(err) // Internal lifecycle violation, not a user-source diagnostic.
	}
	return p
}

func fileKey(name string) string {
	return strings.ToLower(path.Clean(strings.ReplaceAll(name, `\`, "/")))
}

func (p *Program) Name() string                         { return p.name }
func (p *Program) Symbol() *ast.Symbol                  { return p.symbol }
func (p *Program) FormattingDialect() vbaformat.Dialect { return p.formattingDialect }
func (p *Program) SourceFiles() []*ast.SourceFile {
	return append([]*ast.SourceFile(nil), p.files...)
}
func (p *Program) SourceFile(fileName string) *ast.SourceFile {
	return p.filesByName[fileKey(fileName)]
}
func (p *Program) Module(name string) *ast.SourceFile {
	if symbol := p.symbol.Exports.Lookup(name); symbol != nil {
		return ast.SourceFileOf(symbol.ValueDeclaration)
	}
	return nil
}
func (p *Program) ParseDiagnostics() []*ast.Diagnostic {
	var result []*ast.Diagnostic
	for _, file := range p.files {
		result = append(result, file.ParseDiagnostics...)
	}
	return result
}
func (p *Program) BindDiagnostics() []ast.BindingDiagnostic {
	var result []ast.BindingDiagnostic
	for _, file := range p.files {
		result = append(result, file.BindDiagnostics...)
	}
	return result
}

// GetTypeChecker lazily creates the semantic view of this immutable snapshot.
// The completed checker supports concurrent, read-only queries.
func (p *Program) GetTypeChecker() *checker.Checker {
	p.checkerOnce.Do(func() { p.checker = checker.NewChecker(p) })
	return p.checker
}

func (p *Program) GetSemanticDiagnostics(file *ast.SourceFile) []checker.Diagnostic {
	return p.GetTypeChecker().GetDiagnostics(file)
}

func (p *Program) ObjectFixtures() []fixture.Binding {
	return append([]fixture.Binding(nil), p.objectFixtures...)
}

func (p *Program) NativeObjectFixtures() []fixture.Binding {
	return append([]fixture.Binding(nil), p.nativeObjectFixtures...)
}

// ConversionLocale returns immutable project configuration for lowering.
func (p *Program) ConversionLocale() vbalocale.Settings {
	return p.conversionLocale.Clone()
}
