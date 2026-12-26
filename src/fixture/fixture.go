// Package fixture describes explicitly selected VBA object factories.
// It contains no runtime registry and no built-in object implementations.
package fixture

import (
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"strings"
	"unicode"
	"unicode/utf8"
)

type Binding struct {
	ProgID   string `json:"progId"`
	Factory  string `json:"factory"`
	Manifest string `json:"manifest,omitempty"`
}

type Manifest struct {
	Sources       []string `json:"sources"`
	CreateObjects Objects  `json:"createObjects"`
}

type Objects map[string]string

// Preserve duplicate detection even for repeated identical JSON property names.
func (o *Objects) UnmarshalJSON(data []byte) error {
	d := json.NewDecoder(strings.NewReader(string(data)))
	token, err := d.Token()
	if err != nil {
		return err
	}
	if token != json.Delim('{') {
		return fmt.Errorf("createObjects must be an object")
	}
	values := Objects{}
	seen := map[string]bool{}
	for d.More() {
		token, err = d.Token()
		if err != nil {
			return err
		}
		name := token.(string)
		if err := ValidateProgID(name); err != nil {
			return err
		}
		key := FoldProgID(name)
		if seen[key] {
			return fmt.Errorf("duplicate fixture ProgID %q", name)
		}
		seen[key] = true
		var factory string
		if err = d.Decode(&factory); err != nil {
			return err
		}
		if factory == "" {
			return fmt.Errorf("empty factory for %q", name)
		}
		values[name] = factory
	}
	if _, err = d.Token(); err != nil {
		return err
	}
	*o = values
	return nil
}

func (m *Manifest) UnmarshalJSON(data []byte) error {
	d := json.NewDecoder(strings.NewReader(string(data)))
	token, err := d.Token()
	if err != nil {
		return err
	}
	if token != json.Delim('{') {
		return fmt.Errorf("fixture manifest must be an object")
	}
	seen := map[string]bool{}
	for d.More() {
		token, err = d.Token()
		if err != nil {
			return err
		}
		key := token.(string)
		if seen[key] {
			return fmt.Errorf("duplicate fixture field %q", key)
		}
		seen[key] = true
		switch key {
		case "sources":
			err = d.Decode(&m.Sources)
		case "createObjects":
			err = d.Decode(&m.CreateObjects)
		default:
			return fmt.Errorf("unknown fixture field %q", key)
		}
		if err != nil {
			return err
		}
	}
	_, err = d.Token()
	return err
}

func Parse(r io.Reader) (Manifest, error) {
	var m Manifest
	d := json.NewDecoder(r)
	d.DisallowUnknownFields()
	if err := d.Decode(&m); err != nil {
		return m, err
	}
	var trailing any
	if err := d.Decode(&trailing); err != io.EOF {
		if err == nil {
			err = fmt.Errorf("unexpected data after fixture manifest")
		}
		return m, err
	}
	if len(m.Sources) == 0 || len(m.CreateObjects) == 0 {
		return m, fmt.Errorf("fixture requires sources and createObjects")
	}
	for _, source := range m.Sources {
		if source == "" {
			return m, fmt.Errorf("fixture source pattern is empty")
		}
	}
	return m, nil
}

// ASCII case folding matches runtime ProgID lookup; all other UTF-16 units are exact.
func FoldProgID(s string) string {
	return strings.Map(func(r rune) rune {
		if r >= 'A' && r <= 'Z' {
			return r + ('a' - 'A')
		}
		return r
	}, s)
}
func ValidateProgID(s string) error {
	if s == "" || !utf8.ValidString(s) || strings.TrimSpace(s) != s {
		return fmt.Errorf("invalid fixture ProgID %q", s)
	}
	for _, r := range s {
		if unicode.IsControl(r) {
			return fmt.Errorf("invalid fixture ProgID %q", s)
		}
	}
	return nil
}
func RegisterFlags(flags *flag.FlagSet) *[]string {
	var paths []string
	flags.Func("fixture", "VBA object fixture manifest (repeatable)", func(path string) error {
		if path == "" {
			return fmt.Errorf("fixture path is empty")
		}
		paths = append(paths, path)
		return nil
	})
	return &paths
}
