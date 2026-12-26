package project

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strings"

	"sihlfall.ch/vambas-vai/compiler"
	"sihlfall.ch/vambas-vai/fixture"
)

func (c *Config) loadFixtures(ctx context.Context, paths []string) error {
	seen := map[string]string{}
	manifests := map[string]bool{}
	sources := map[string]bool{}
	for _, input := range c.Sources {
		sources[filepath.Clean(input.FileName)] = true
	}
	for _, path := range paths {
		if err := ctx.Err(); err != nil {
			return err
		}
		absolute, err := filepath.Abs(path)
		if err != nil {
			return err
		}
		if manifests[absolute] {
			continue
		}
		manifests[absolute] = true
		file, err := os.Open(absolute)
		if err != nil {
			return err
		}
		manifest, err := fixture.Parse(file)
		file.Close()
		if err != nil {
			return fmt.Errorf("fixture %s: %w", absolute, err)
		}
		c.FixtureFiles = append(c.FixtureFiles, absolute)
		for _, pattern := range manifest.Sources {
			if !filepath.IsAbs(pattern) {
				pattern = filepath.Join(filepath.Dir(absolute), pattern)
			}
			matches, err := filepath.Glob(pattern)
			if err != nil {
				return fmt.Errorf("fixture %s: invalid source pattern %q: %w", absolute, pattern, err)
			}
			if len(matches) == 0 {
				return fmt.Errorf("fixture %s: no sources match %q", absolute, pattern)
			}
			for _, name := range matches {
				name = filepath.Clean(name)
				switch strings.ToLower(filepath.Ext(name)) {
				case ".bas", ".cls":
				default:
					return fmt.Errorf("fixture %s: source %s must be .bas or .cls", absolute, name)
				}
				if sources[name] {
					continue
				}
				sources[name] = true
				c.Sources = append(c.Sources, compiler.SourceFileInput{FileName: name, Fixture: true})
			}
		}
		var names []string
		for name := range manifest.CreateObjects {
			names = append(names, name)
		}
		sort.Strings(names)
		for _, name := range names {
			key := fixture.FoldProgID(name)
			if previous, ok := seen[key]; ok {
				return fmt.Errorf("duplicate fixture ProgID %q in %s and %s", name, previous, absolute)
			}
			seen[key] = absolute
			c.ObjectFixtures = append(c.ObjectFixtures, fixture.Binding{ProgID: name, Factory: manifest.CreateObjects[name], Manifest: absolute})
		}
	}
	return nil
}
