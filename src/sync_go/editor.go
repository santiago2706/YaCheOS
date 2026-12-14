package syncgo

import (
	"errors"
	"strings"
	"unicode/utf8"
)

var (
	errNilEditorVFS = errors.New("editor VFS is nil")
	errInvalidUTF8  = errors.New("el archivo no contiene texto UTF-8 válido")
	errNULCharacter = errors.New("el editor no admite caracteres NUL")
)

// TextEditor provides text-file operations over the shared VFS contract.
type TextEditor struct {
	vfs *ConcurrentVFS
}

func NewTextEditor(vfs *ConcurrentVFS) *TextEditor {
	return &TextEditor{vfs: vfs}
}

func (e *TextEditor) Open(path string) (string, error) {
	if e == nil || e.vfs == nil {
		return "", errNilEditorVFS
	}

	content, err := e.vfs.ReadFile(path)
	if err != nil {
		return "", err
	}
	if !utf8.Valid(content) {
		return "", errInvalidUTF8
	}
	return string(content), nil
}

func (e *TextEditor) Save(path, content string) error {
	if e == nil || e.vfs == nil {
		return errNilEditorVFS
	}
	if !utf8.ValidString(content) {
		return errInvalidUTF8
	}
	if strings.IndexByte(content, 0) >= 0 {
		return errNULCharacter
	}
	return e.vfs.WriteFile(path, []byte(content))
}
