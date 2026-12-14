package syncgo

import (
	"fmt"
	"sync"
	"testing"
)

type testFileStore struct {
	files map[string][]byte
}

func (s *testFileStore) ReadFile(path string) ([]byte, error) {
	content, ok := s.files[path]
	if !ok {
		return nil, fmt.Errorf("file %q not found", path)
	}
	return content, nil
}

func (s *testFileStore) WriteFile(path string, content []byte) error {
	s.files[path] = content
	return nil
}

func TestConcurrentVFSReadWritePreservesWholeFiles(t *testing.T) {
	store := &testFileStore{files: map[string][]byte{"note.txt": []byte("initial")}}
	vfs := NewConcurrentVFS(store)
	values := []string{"first complete value", "second complete value", "third complete value"}

	var wg sync.WaitGroup
	errs := make(chan error, 4)
	for worker := 0; worker < 4; worker++ {
		wg.Add(1)
		go func(worker int) {
			defer wg.Done()
			for i := 0; i < 250; i++ {
				if worker == 0 {
					if err := vfs.WriteFile("note.txt", []byte(values[i%len(values)])); err != nil {
						errs <- err
						return
					}
					continue
				}

				content, err := vfs.ReadFile("note.txt")
				if err != nil {
					errs <- err
					return
				}
				if string(content) != "initial" && !contains(values, string(content)) {
					errs <- fmt.Errorf("observed partial file contents %q", content)
					return
				}
			}
		}(worker)
	}
	wg.Wait()
	close(errs)
	for err := range errs {
		t.Error(err)
	}

	final, err := vfs.ReadFile("note.txt")
	if err != nil {
		t.Fatal(err)
	}
	if !contains(values, string(final)) {
		t.Fatalf("unexpected final content %q", final)
	}
}

func TestTextEditorRoundTripAndRejectsBinaryOrNUL(t *testing.T) {
	vfs := NewConcurrentVFS(&testFileStore{files: make(map[string][]byte)})
	editor := NewTextEditor(vfs)
	const text = "línea uno\nlínea dos"

	if err := editor.Save("/notes.txt", text); err != nil {
		t.Fatalf("Save() error = %v", err)
	}
	got, err := editor.Open("/notes.txt")
	if err != nil {
		t.Fatalf("Open() error = %v", err)
	}
	if got != text {
		t.Fatalf("Open() = %q, want %q", got, text)
	}
	if err := editor.Save("/notes.txt", "no\x00válido"); err == nil {
		t.Fatal("Save() accepted a NUL character")
	}

	if err := vfs.WriteFile("/binary", []byte{0xff}); err != nil {
		t.Fatal(err)
	}
	if _, err := editor.Open("/binary"); err == nil {
		t.Fatal("Open() accepted non-UTF-8 file content")
	}
}

func contains(values []string, value string) bool {
	for _, candidate := range values {
		if candidate == value {
			return true
		}
	}
	return false
}
