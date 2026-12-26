package project

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/typelib"
)

func loadReferences(ctx context.Context, manifest, root string, entries, explicit []string, loaded *[]string) ([]typelib.Library, error) {
	base := root
	if manifest != "" {
		base = filepath.Dir(manifest)
	}
	var libraries []typelib.Library
	add := func(path string) (typelib.Library, error) {
		if err := ctx.Err(); err != nil {
			return typelib.Library{}, err
		}
		l, err := typelib.Load(path)
		if err != nil {
			return l, fmt.Errorf("COM reference %s: %w", path, err)
		}
		absolute, err := filepath.Abs(path)
		if err != nil {
			return l, err
		}
		*loaded = append(*loaded, absolute)
		for _, old := range libraries {
			if typelib.EqualGUID(old.GUID, l.GUID) {
				if old.Major != l.Major || old.Minor != l.Minor || old.LCID != l.LCID {
					return l, fmt.Errorf("conflicting versions of COM reference %s", l.Name)
				}
				return old, nil
			}
			if strings.EqualFold(old.Name, l.Name) {
				return l, fmt.Errorf("duplicate COM reference namespace %s", l.Name)
			}
		}
		libraries = append(libraries, l)
		return l, nil
	}
	for _, path := range explicit {
		if _, err := add(path); err != nil {
			return nil, err
		}
	}
	for _, entry := range entries {
		path := unquote(entry)
		guid := ""
		var major, minor uint64
		var locale uint64
		if strings.HasPrefix(path, `*\G`) {
			fields := strings.Split(path[3:], "#")
			if len(fields) < 4 || !typelib.ValidGUID(fields[0]) {
				return nil, fmt.Errorf("invalid COM reference %q", entry)
			}
			guid = fields[0]
			version := strings.Split(fields[1], ".")
			if len(version) != 2 {
				return nil, fmt.Errorf("invalid COM reference version %q", fields[1])
			}
			var err error
			major, err = strconv.ParseUint(version[0], 16, 16)
			if err != nil {
				return nil, err
			}
			minor, err = strconv.ParseUint(version[1], 16, 16)
			if err != nil {
				return nil, err
			}
			locale, err = strconv.ParseUint(fields[2], 16, 32)
			if err != nil {
				return nil, err
			}
			path = fields[3]
		} else if strings.HasPrefix(path, "{") && strings.Contains(path, ";") {
			_, path, _ = strings.Cut(path, ";")
			path = unquote(path)
		}
		found := false
		for _, old := range libraries {
			if guid != "" && typelib.EqualGUID(guid, old.GUID) {
				if uint64(old.Major) != major || uint64(old.Minor) != minor || uint64(old.LCID) != locale {
					return nil, fmt.Errorf("COM reference identity/version mismatch: %s", entry)
				}
				found = true
				break
			}
		}
		if found {
			continue
		}
		path = filepath.FromSlash(strings.ReplaceAll(unquote(path), `\`, "/"))
		if !filepath.IsAbs(path) {
			path = filepath.Join(base, path)
		}
		// VB6 records the machine's original DLL/TLB path. A same-named
		// snapshot can travel with the project and is checked against the LIBID.
		if guid != "" && !strings.EqualFold(filepath.Ext(path), ".json") {
			snapshot, err := referenceSnapshotPath(path, base)
			if err != nil {
				return nil, err
			}
			if snapshot != "" {
				path = snapshot
			}
		}
		l, err := add(path)
		if err != nil {
			return nil, err
		}
		if guid != "" && (!typelib.EqualGUID(guid, l.GUID) || uint64(l.Major) != major || uint64(l.Minor) != minor || uint64(l.LCID) != locale) {
			return nil, fmt.Errorf("COM reference identity/version mismatch: %s", entry)
		}
	}
	return resolveRegisteredReferences(ctx, libraries)
}

func referenceSnapshotPath(path, base string) (string, error) {
	besideNative := strings.TrimSuffix(path, filepath.Ext(path)) + ".json"
	besideManifest := filepath.Join(base, filepath.Base(besideNative))
	for _, snapshot := range []string{besideNative, besideManifest} {
		if _, err := os.Stat(snapshot); err == nil {
			return snapshot, nil
		} else if !os.IsNotExist(err) {
			return "", fmt.Errorf("COM reference snapshot %s: %w", snapshot, err)
		}
		if besideNative == besideManifest {
			break
		}
	}
	return "", nil
}

func resolveRegisteredReferences(ctx context.Context, libraries []typelib.Library) ([]typelib.Library, error) {
	byGUID := make(map[string]bool)
	byName := make(map[string]bool)
	attempted := make(map[typelib.LibraryIdentity]bool)
	for _, library := range libraries {
		byGUID[library.Identity().GUID] = true
		byName[strings.ToLower(library.Name)] = true
	}
	for i := 0; i < len(libraries); i++ {
		for _, t := range libraries[i].Types {
			for _, member := range t.Members {
				ref := member.Result.Object
				if member.Unsupported != "" || ref == nil || ref.Unavailable {
					continue
				}
				identity := ref.Library.Canonical()
				if byGUID[identity.GUID] || attempted[identity] {
					continue
				}
				if err := ctx.Err(); err != nil {
					return nil, err
				}
				attempted[identity] = true
				library, err := typelib.LoadRegistered(identity)
				if err != nil || byName[strings.ToLower(library.Name)] {
					continue // The checker diagnoses an unresolved type when the member is used.
				}
				libraries = append(libraries, library)
				byGUID[identity.GUID] = true
				byName[strings.ToLower(library.Name)] = true
			}
		}
	}
	return libraries, nil
}
func cloneReferences(in []typelib.Library) []typelib.Library {
	out := make([]typelib.Library, len(in))
	for i, l := range in {
		out[i] = typelib.Clone(l)
	}
	return out
}
