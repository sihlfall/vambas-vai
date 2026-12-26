// Package project owns workspace configuration, document overlays, and immutable
// snapshots. Like typescript-go, it sits above compiler and below the server.
package project

import (
	"bufio"
	"context"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/compiler"
	"sihlfall.ch/vambas-vai/fixture"
	"sihlfall.ch/vambas-vai/preprocessor"
	"sihlfall.ch/vambas-vai/typelib"
)

// ConversionLocaleSettings is shared with compiler.ProgramOptions.
type ConversionLocaleSettings = compiler.ConversionLocaleSettings

const ControlProject = "control"

type Config struct {
	Application            *compiler.ApplicationMetadata
	ConversionLocale       ConversionLocaleSettings
	ObjectFixtures         []fixture.Binding
	FixtureFiles           []string
	ConditionalCompilation preprocessor.Options
	Root                   string
	ProjectFile            string
	ProjectType            string // Case-folded VB6 Type= value, e.g. exe or control.
	Name                   string
	Startup                string // VB6 startup form name or "Sub Main"; empty when unspecified.
	SourceEncoding         string
	Sources                []compiler.SourceFileInput
	References             []string
	ReferenceLibraries     []typelib.Library
	ReferenceFiles         []string // Resolved inputs, including explicitly supplied snapshots.
}

type LoadOptions struct {
	ConversionLocale       ConversionLocaleSettings
	ConditionalCompilation preprocessor.Settings
	Root                   string
	ProjectFile            string
	// Auto honors Unicode BOMs, prefers UTF-8, then falls back to Windows-1252.
	// Windows1252 forces that code page for BOM-less files; UTF8 is strict.
	SourceEncoding string
	FixturePaths   []string
	ReferencePaths []string // Explicit .tlb/.dll/.ocx or portable .json snapshots.
	// An explicit backend target supplies its pointer width for automatic profiles.
	TargetPointerBits int
}

// LoadConfig loads one VB project. Without an explicit manifest it selects the
// sole .vbp in root, or infers a project from .bas/.cls/.frm files recursively.
// Multiple manifests require a selection instead of mixing their namespaces.
func LoadConfig(ctx context.Context, root, projectFile string) (Config, error) {
	return LoadConfigWithOptions(ctx, LoadOptions{Root: root, ProjectFile: projectFile})
}

func LoadConfigWithOptions(ctx context.Context, options LoadOptions) (Config, error) {
	c := Config{ConversionLocale: options.ConversionLocale}
	if err := ctx.Err(); err != nil {
		return c, err
	}
	encoding, err := sourceEncoding(options.SourceEncoding)
	if err != nil {
		return c, err
	}
	c.SourceEncoding = encoding
	root, projectFile := options.Root, options.ProjectFile
	if root == "" && projectFile == "" {
		if len(options.FixturePaths) > 0 {
			return c, fmt.Errorf("fixture loading requires a project root or project file")
		}
		if c.ConversionLocale, err = c.ConversionLocale.Load(); err != nil {
			return c, err
		}
		if _, _, err = c.ConversionLocale.Resolve(); err != nil {
			return c, err
		}
		c.ConditionalCompilation, err = preprocessor.ResolveSettings(compilationSettings(options, c.ProjectType), "", c.ConversionLocale.Tables...)
		return c, err
	}
	if root == "" {
		projectFile, err = filepath.Abs(projectFile)
		if err != nil {
			return c, err
		}
		root = filepath.Dir(projectFile)
	}
	c.Root, err = filepath.Abs(root)
	if err != nil {
		return c, err
	}
	if projectFile == "" {
		entries, err := os.ReadDir(c.Root)
		if err != nil {
			return c, err
		}
		for _, entry := range entries {
			if !entry.IsDir() && strings.EqualFold(filepath.Ext(entry.Name()), ".vbp") {
				if projectFile != "" {
					return c, fmt.Errorf("multiple .vbp files: select initializationOptions.projectFile")
				}
				projectFile = entry.Name()
			}
		}
	}
	c.Name = filepath.Base(c.Root)
	manifestConstants, seenCondComp := "", false
	var fixturePaths []string
	if projectFile != "" {
		if !filepath.IsAbs(projectFile) {
			projectFile = filepath.Join(c.Root, projectFile)
		}
		c.ProjectFile = filepath.Clean(projectFile)
		data, err := os.ReadFile(c.ProjectFile)
		if err != nil {
			return c, err
		}
		c.Name = strings.TrimSuffix(filepath.Base(projectFile), filepath.Ext(projectFile))
		defaultTitle := c.Name
		c.Application = &compiler.ApplicationMetadata{Major: 1}
		text, err := decodeSource(data, encoding)
		if err != nil {
			return c, fmt.Errorf("%s: %w", c.ProjectFile, err)
		}
		scan := bufio.NewScanner(strings.NewReader(text))
		for scan.Scan() {
			if err := ctx.Err(); err != nil {
				return c, err
			}
			key, value, ok := strings.Cut(scan.Text(), "=")
			if !ok {
				continue
			}
			key, value = strings.ToLower(strings.TrimSpace(key)), strings.TrimSpace(value)
			kind, module := ast.ModuleKindUnspecified, ""
			switch key {
			case "locale":
				c.ConversionLocale.Locale = unquote(value)
				continue
			case "systemlocalefrom":
				c.ConversionLocale.SystemLocaleFrom = unquote(value)
				continue
			case "cclocale":
				options.ConditionalCompilation.Locale = unquote(value)
				continue
			case "condcomp":
				if seenCondComp {
					return c, fmt.Errorf("duplicate CondComp entry in %s", projectFile)
				}
				manifestConstants, seenCondComp = value, true
				continue
			case "name":
				c.Name = unquote(value)
				continue
			case "type":
				c.ProjectType = strings.ToLower(unquote(value))
				continue
			case "startup":
				c.Startup = unquote(value)
				continue
			case "title":
				if len(value) >= 2 && value[0] == '"' && value[len(value)-1] == '"' {
					value = strings.ReplaceAll(value[1:len(value)-1], `""`, `"`)
				}
				c.Application.Title = value
				continue
			case "majorver", "minorver", "revisionver":
				version, err := strconv.ParseUint(value, 10, 16)
				if err != nil || version > 9999 {
					return c, fmt.Errorf("invalid %s in %s: %q must be an integer from 0 to 9999", key, projectFile, value)
				}
				switch key {
				case "majorver":
					c.Application.Major = int16(version)
				case "minorver":
					c.Application.Minor = int16(version)
				case "revisionver":
					c.Application.Revision = int16(version)
				}
				continue
			case "fixture":
				name := filepath.FromSlash(strings.ReplaceAll(unquote(value), `\`, "/"))
				if name == "" {
					return c, fmt.Errorf("empty Fixture entry in %s", projectFile)
				}
				if !filepath.IsAbs(name) {
					name = filepath.Join(filepath.Dir(c.ProjectFile), name)
				}
				fixturePaths = append(fixturePaths, filepath.Clean(name))
				continue
			case "reference", "object":
				c.References = append(c.References, value)
				continue
			case "module", "class":
				left, right, ok := strings.Cut(value, ";")
				if !ok {
					return c, fmt.Errorf("invalid %s entry in %s", key, projectFile)
				}
				module, value = strings.TrimSpace(left), strings.TrimSpace(right)
				kind = ast.ModuleKindStandard
				if key == "class" {
					kind = ast.ModuleKindClass
				}
			case "form":
				kind = ast.ModuleKindUserForm
			case "usercontrol":
				kind = ast.ModuleKindUserControl
			case "propertypage":
				kind = ast.ModuleKindPropertyPage
			default:
				continue
			}
			if kind.IsControlComponent() && unquote(value) == "" {
				return c, fmt.Errorf("empty %s entry in %s", key, projectFile)
			}
			name := filepath.FromSlash(strings.ReplaceAll(unquote(value), `\`, "/"))
			if !filepath.IsAbs(name) {
				name = filepath.Join(filepath.Dir(c.ProjectFile), name)
			}
			c.Sources = append(c.Sources, compiler.SourceFileInput{FileName: filepath.Clean(name), ModuleName: module, ModuleKind: kind})
		}
		if err := scan.Err(); err != nil {
			return c, err
		}
		if c.Application.Title == "" {
			c.Application.Title = defaultTitle
		}
	} else {
		err := filepath.WalkDir(c.Root, func(name string, entry fs.DirEntry, err error) error {
			if err != nil {
				return err
			}
			if err := ctx.Err(); err != nil {
				return err
			}
			if entry.IsDir() {
				if name != c.Root && (strings.HasPrefix(entry.Name(), ".") || entry.Name() == "node_modules" || entry.Name() == "dist" || entry.Name() == "build") {
					return filepath.SkipDir
				}
				return nil
			}
			switch strings.ToLower(filepath.Ext(name)) {
			case ".bas", ".cls", ".frm", ".ctl", ".pag":
				c.Sources = append(c.Sources, compiler.SourceFileInput{FileName: name})
			}
			return nil
		})
		if err != nil {
			return c, err
		}
	}
	if c.ConversionLocale, err = c.ConversionLocale.Load(); err != nil {
		return c, err
	}
	if _, _, err = c.ConversionLocale.Resolve(); err != nil {
		return c, err
	}
	c.ConditionalCompilation, err = preprocessor.ResolveSettings(compilationSettings(options, c.ProjectType), manifestConstants, c.ConversionLocale.Tables...)
	if err != nil {
		return c, fmt.Errorf("conditional compilation configuration: %w", err)
	}
	if err := c.loadFixtures(ctx, append(fixturePaths, options.FixturePaths...)); err != nil {
		return c, err
	}
	sort.SliceStable(c.Sources, func(i, j int) bool { return c.Sources[i].FileName < c.Sources[j].FileName })
	for i := range c.Sources {
		if err := ctx.Err(); err != nil {
			return c, err
		}
		data, err := os.ReadFile(c.Sources[i].FileName)
		if err != nil {
			return c, err
		}
		text, err := decodeSource(data, encoding)
		if err != nil {
			return c, fmt.Errorf("%s: %w", c.Sources[i].FileName, err)
		}
		c.Sources[i].Text = text
	}
	c.ReferenceLibraries, err = loadReferences(ctx, c.ProjectFile, c.Root, c.References, options.ReferencePaths, &c.ReferenceFiles)
	if err != nil {
		return c, err
	}
	return c, nil
}

func compilationSettings(options LoadOptions, projectType string) preprocessor.Settings {
	settings := options.ConditionalCompilation
	if name := strings.TrimSpace(settings.Profile); name != "" && !strings.EqualFold(name, "auto") {
		return settings
	}
	if projectType == ControlProject && (options.TargetPointerBits == 0 || options.TargetPointerBits == 32) {
		settings.Profile = "windows-vb6-32"
	} else if options.TargetPointerBits != 0 {
		settings.Profile = fmt.Sprintf("windows-vba7-%d", options.TargetPointerBits)
	}
	return settings
}

func unquote(s string) string { return strings.Trim(strings.TrimSpace(s), `"`) }

// codeText masks an overlay BOM while preserving decoded document coordinates.
// Serialized class and form headers are parsed directly and remain in the AST.
func codeText(text string) string {
	end := 0
	if strings.HasPrefix(text, "\ufeff") {
		end = 3
	}
	if end == 0 {
		return text
	}
	masked := []byte(text[:end])
	for i, b := range masked {
		if b != '\r' && b != '\n' {
			masked[i] = ' '
		}
	}
	return string(masked) + text[end:]
}
