package main

import (
	"path/filepath"
	"syscall"
)

func drives() []string {
	found, _ := filepath.Glob("/Volumes/*")
	return found
}

func freeSpace(path string) (uint64, error) {
	var s syscall.Statfs_t
	err := syscall.Statfs(path, &s)
	return s.Bavail * uint64(s.Bsize), err
}
