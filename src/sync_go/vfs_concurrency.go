package syncgo

import (
	"errors"
	"sync"
)

var errNilFileStore = errors.New("VFS file store is nil")

// VFSFileStore is the Go contract for a VFS implementation, including adapters
// to the C vfs_cli. Writes replace a complete file atomically.
type VFSFileStore interface {
	ReadFile(path string) ([]byte, error)
	WriteFile(path string, content []byte) error
}

// ConcurrentVFS permits parallel reads and serializes writes with reads, so a
// caller sees either the complete previous file or the complete next file.
type ConcurrentVFS struct {
	store VFSFileStore
	mu    sync.RWMutex
}

func NewConcurrentVFS(store VFSFileStore) *ConcurrentVFS {
	return &ConcurrentVFS{store: store}
}

func (v *ConcurrentVFS) ReadFile(path string) ([]byte, error) {
	if v == nil || v.store == nil {
		return nil, errNilFileStore
	}

	v.mu.RLock()
	defer v.mu.RUnlock()

	content, err := v.store.ReadFile(path)
	if err != nil {
		return nil, err
	}
	return append([]byte(nil), content...), nil
}

func (v *ConcurrentVFS) WriteFile(path string, content []byte) error {
	if v == nil || v.store == nil {
		return errNilFileStore
	}

	v.mu.Lock()
	defer v.mu.Unlock()
	return v.store.WriteFile(path, append([]byte(nil), content...))
}
