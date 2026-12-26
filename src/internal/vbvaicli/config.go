package vbvaicli

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/internal/nativebuild"
)

type configuration struct {
	Options  map[string]json.RawMessage            `json:"options"`
	Profiles map[string]map[string]json.RawMessage `json:"profiles"`
}

func (o *options) loadConfig() error {
	if o.config == "" {
		if o.configProfile != "" {
			return fmt.Errorf("-config-profile requires -config")
		}
		return nil
	}
	absolute, err := filepath.Abs(o.config)
	if err != nil {
		return err
	}
	o.config = absolute
	data, err := os.ReadFile(absolute)
	if err != nil {
		return err
	}
	decoder := json.NewDecoder(bytes.NewReader(data))
	decoder.DisallowUnknownFields()
	var config configuration
	if !strings.HasPrefix(strings.TrimSpace(string(data)), "{") {
		return fmt.Errorf("configuration must be a JSON object")
	}
	if err := decoder.Decode(&config); err != nil {
		return fmt.Errorf("configuration %s: %w", absolute, err)
	}
	if err := decoder.Decode(new(any)); err != io.EOF {
		return fmt.Errorf("configuration %s must contain one JSON object", absolute)
	}
	values := make(map[string]json.RawMessage)
	for name, value := range config.Options {
		values[name] = value
	}
	if o.configProfile != "" {
		profile, ok := config.Profiles[o.configProfile]
		if !ok {
			return fmt.Errorf("configuration profile %q does not exist", o.configProfile)
		}
		for name, value := range profile {
			values[name] = value
		}
	}
	names := make([]string, 0, len(values))
	for name := range values {
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		f := o.flags.Lookup(name)
		if f == nil || name == "config" || name == "config-profile" || name == "h" || name == "help" {
			return fmt.Errorf("unknown or invalid configuration option %q", name)
		}
		var value any
		if err := json.Unmarshal(values[name], &value); err != nil {
			return err
		}
		var items []any
		if list, ok := value.([]any); ok {
			switch name {
			case "backend-arg", "linker-arg", "reference", "com-events", "define", "compat", "fixture", "locale-file", "test-id":
			default:
				return fmt.Errorf("configuration option %s requires a scalar value", name)
			}
			items = list
		} else {
			items = []any{value}
		}
		// Validate even a value overridden at the command line. A separate flag
		// set keeps validation from appending to repeatable effective options.
		validator := newOptions(o.command)
		for _, item := range items {
			text, err := configScalar(item)
			if err != nil {
				return fmt.Errorf("configuration option %s: %w", name, err)
			}
			if err := validator.flags.Set(name, text); err != nil {
				return fmt.Errorf("configuration option %s: %w", name, err)
			}
			if name == "optimization" && !nativebuild.ValidOptimization(text) {
				return fmt.Errorf("configuration option optimization: invalid level %q", text)
			}
			if o.set[name] {
				continue
			}
			if configPath(name, text) {
				text = filepath.Join(filepath.Dir(absolute), text)
			}
			if err := o.flags.Set(name, text); err != nil {
				return fmt.Errorf("configuration option %s: %w", name, err)
			}
		}
		o.set[name] = true
	}
	return nil
}

func configScalar(value any) (string, error) {
	switch value := value.(type) {
	case string:
		return value, nil
	case bool:
		return strconv.FormatBool(value), nil
	case float64:
		return strconv.FormatFloat(value, 'g', -1, 64), nil
	default:
		return "", fmt.Errorf("expected a string, boolean, number or an array of those values")
	}
}

func configPath(name, value string) bool {
	if value == "" || value == "-" || filepath.IsAbs(value) {
		return false
	}
	switch name {
	case "o", "o:ir", "o:semantic-ir", "runtime", "workdir", "reference", "fixture", "locale-file", "json-report", "junit":
		return true
	case "clang":
		return strings.ContainsAny(value, "/\\") || strings.HasPrefix(value, ".")
	}
	return false
}
