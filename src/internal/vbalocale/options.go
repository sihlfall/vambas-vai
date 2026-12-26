// Package vbalocale owns conversion-locale identities and compiler configuration.
// It is independent of the AST, semantic IR and native backend.
package vbalocale

import (
	"bytes"
	"encoding/json"
	"flag"
	"fmt"
	"os"
	"strings"

	"sihlfall.ch/vambas-vai/internal/vbalocale/localedata"
)

type Kind uint8

const (
	Unspecified Kind = iota
	System
	Fixed
	Caller // Private adapter context; never a source/configuration selection.
)

type Ref struct {
	Kind Kind
	Name string
}

func (r Ref) String() string {
	switch r.Kind {
	case System:
		return "system"
	case Fixed:
		return "fixed(" + r.Name + ")"
	case Caller:
		return "caller"
	}
	return "unspecified"
}
func (r Ref) Valid() bool {
	return (r.Kind == System || r.Kind == Caller) && r.Name == "" || r.Kind == Fixed && validName(r.Name)
}
func validName(name string) bool {
	if name == "" {
		return false
	}
	for i, c := range name {
		if c >= 'A' && c <= 'Z' || c >= 'a' && c <= 'z' || c >= '0' && c <= '9' || i > 0 && (c == '-' || c == '_') {
			continue
		}
		return false
	}
	return true
}

func Find(name string, custom []Table) (Table, bool) {
	if t, ok := Lookup(name); ok {
		return t, true
	}
	for _, t := range custom {
		if asciiEqual(name, t.Name) {
			return t, true
		}
	}
	return Table{}, false
}

func Parse(name string) (Ref, error) { return parse(name, nil) }
func parse(name string, custom []Table) (Ref, error) {
	name = strings.TrimSpace(name)
	if name == "" || asciiEqual(name, "system") {
		return Ref{Kind: System}, nil
	}
	if t, ok := Find(name, custom); ok {
		return Ref{Kind: Fixed, Name: t.Name}, nil
	}
	return Ref{}, fmt.Errorf("unsupported conversion locale %q; use system, iso, invariant, a built-in name or -locale-file (the #If locale is -cc-locale, project key ccLocale)", name)
}

const DefaultSources = "env,os,iso"

func Sources(text string) ([]string, error) { return sources(text, nil) }
func sources(text string, custom []Table) ([]string, error) {
	if text == "" {
		text = DefaultSources
	}
	parts := strings.Split(strings.ToLower(text), ",")
	seen := map[string]bool{}
	for i, part := range parts {
		part = strings.TrimSpace(part)
		parts[i] = part
		if part == "" || seen[part] {
			return nil, fmt.Errorf("invalid system locale source chain %q", text)
		}
		seen[part] = true
		if i == len(parts)-1 {
			if t, ok := Find(part, custom); ok {
				parts[i] = t.Name
			} else {
				return nil, fmt.Errorf("system locale source chain must end with a known fixed locale")
			}
		} else if part != "env" && part != "os" {
			return nil, fmt.Errorf("unsupported system locale source %q", part)
		}
	}
	return parts, nil
}

type Settings struct {
	// Compile-in definitions are supplied through compiler APIs and CLI flags,
	// not language-server editor JSON settings.
	Files            []string `json:"-"`
	Tables           []Table  `json:"-"`
	Locale           string   `json:"locale,omitempty"`
	SystemLocaleFrom string   `json:"systemLocaleFrom,omitempty"`
}

func (s Settings) Clone() Settings {
	s.Files = append([]string(nil), s.Files...)
	s.Tables = append([]Table(nil), s.Tables...)
	return s
}

func RegisterFlags(flags *flag.FlagSet) *Settings {
	settings := &Settings{}
	flags.StringVar(&settings.Locale, "locale", "", "conversion locale: system (default), iso, invariant, a built-in or compile-in name")
	flags.Func("locale-file", "compile a v3 conversion/formatting locale JSON file (repeatable)", func(path string) error { settings.Files = append(settings.Files, path); return nil })
	flags.StringVar(&settings.SystemLocaleFrom, "system-locale-from", "", "system locale startup sources: env,os,iso (default); end with a fixed locale")
	return settings
}
func (s Settings) Resolve() (Ref, []string, error) {
	loaded, err := s.Load()
	if err != nil {
		return Ref{}, nil, err
	}
	ref, err := parse(s.Locale, loaded.Tables)
	if err != nil {
		return Ref{}, nil, err
	}
	sources, err := sources(s.SystemLocaleFrom, loaded.Tables)
	return ref, sources, err
}

type Dependency uint8

const (
	Independent Dependency = iota
	Dependent
	Possible
)

// Classify is shared by semantic and source-level consumers. Unknown values
// might contain text; a known text conversion/display operation is dependent.
// ABI-only plumbing and known numeric operations are independent.
func Classify(text, dynamic bool) Dependency {
	if dynamic {
		return Possible
	}
	if text {
		return Dependent
	}
	return Independent
}

// Load snapshots locale files at the compiler boundary. Runtime code never
// opens these paths. Every selection is resolved against this private set.
func (s Settings) Load() (Settings, error) {
	tables := append([]Table(nil), s.Tables...)
	for _, path := range s.Files {
		file, err := os.Open(path)
		if err != nil {
			return Settings{}, err
		}
		definition, err := localedata.ParseDefinition(file)
		file.Close()
		if err != nil {
			return Settings{}, fmt.Errorf("locale file %s: %w", path, err)
		}
		tables = append(tables, FromDefinition(*definition))
	}
	seen := map[string]bool{}
	for _, t := range Builtins() {
		seen[strings.ToLower(t.Name)] = true
	}
	for _, name := range []string{"env", "os", "system", "inherit", "caller"} {
		seen[name] = true
	}
	for _, t := range tables {
		b, err := json.Marshal(t.Definition())
		if err != nil {
			return Settings{}, err
		}
		if _, err := localedata.ParseDefinition(bytes.NewReader(b)); err != nil {
			return Settings{}, err
		}

		name := strings.ToLower(t.Name)
		if seen[name] {
			return Settings{}, fmt.Errorf("duplicate or reserved locale name %q", t.Name)
		}
		seen[name] = true
		if !validName(t.Name) || t.Decimal == "" || t.Negative == "" || t.True == "" || t.False == "" || t.SingleDigits != 7 || t.DoubleDigits != 15 {
			return Settings{}, fmt.Errorf("invalid compile-in locale %q", t.Name)
		}
	}
	s.Tables, s.Files = tables, nil
	return s, nil
}
