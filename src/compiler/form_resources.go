package compiler

import (
	"encoding/binary"
	"fmt"
	"strconv"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/internal/windows1252"
)

// The layout of texts and lists in FRX files was measured:
// llvm/audits/vb6-standard-controls/2026-12-24-frx. They are in the ANSI code
// page, for which Windows-1252 is assumed as for source files.

// formText reads a text that VB6 does not write into the FRM file itself, such
// as one with several lines. $"x.frx":0 has a 32-bit length. "x.frx":0 has one
// of 8 bits, or 255 and one of 16 bits.
func formText(file *ast.SourceFile, value *ast.DesignerValue) (string, error) {
	data, err := formResourceData(file, value)
	if err != nil {
		return "", err
	}
	header, size := 0, uint64(0)
	switch {
	case value.Indirect && len(data) >= 4:
		header, size = 4, uint64(binary.LittleEndian.Uint32(data))
	case !value.Indirect && len(data) >= 1 && data[0] != 255:
		header, size = 1, uint64(data[0])
	case !value.Indirect && len(data) >= 3:
		header, size = 3, uint64(binary.LittleEndian.Uint16(data[1:]))
	default:
		return "", fmt.Errorf("truncated text")
	}
	if size > uint64(len(data)-header) {
		return "", fmt.Errorf("truncated text")
	}
	return windows1252.Decode(data[header : header+int(size)]), nil
}

// formItems reads the texts of List, or the numbers of ItemData as text: a
// 16-bit count, the largest length, and the items with a 16-bit length each.
func formItems(file *ast.SourceFile, value *ast.DesignerValue) ([]string, error) {
	data, err := formResourceData(file, value)
	if err != nil {
		return nil, err
	}
	if value.Indirect || len(data) < 4 {
		return nil, fmt.Errorf("invalid list")
	}
	items := make([]string, binary.LittleEndian.Uint16(data))
	data = data[4:]
	for i := range items {
		if len(data) < 2 {
			return nil, fmt.Errorf("truncated list")
		}
		end := 2 + int(binary.LittleEndian.Uint16(data))
		if end > len(data) {
			return nil, fmt.Errorf("truncated list")
		}
		items[i] = windows1252.Decode(data[2:end])
		data = data[end:]
	}
	return items, nil
}

// itemList joins the items of a list for VambasLoadItems: the number, the length
// of the text in UTF-16 units and the text, each number followed by a colon.
// VB6 gives items without a number the number 0 and ignores surplus numbers.
func itemList(items, numbers []string) (string, error) {
	var out strings.Builder
	for i, item := range items {
		number := int64(0)
		if i < len(numbers) {
			var err error
			number, err = strconv.ParseInt(strings.TrimSpace(numbers[i]), 10, 32)
			if err != nil {
				return "", fmt.Errorf("item number %q", numbers[i])
			}
		}
		fmt.Fprintf(&out, "%d:%d:%s", number, len(utf16.Encode([]rune(item))), item)
	}
	return out.String(), nil
}

// vbText is a VB expression for a text that can contain line breaks and other
// control characters.
func vbText(text string) string {
	var parts []string
	start := 0
	for i, r := range text {
		if r >= ' ' && r != 0x85 && r != 0x2028 && r != 0x2029 {
			continue
		}
		if start < i {
			parts = append(parts, vbQuote(text[start:i]))
		}
		parts = append(parts, fmt.Sprintf("VBA.ChrW$(%d)", r))
		start = i + len(string(r))
	}
	if start < len(text) || len(parts) == 0 {
		parts = append(parts, vbQuote(text[start:]))
	}
	return strings.Join(parts, " & ")
}
