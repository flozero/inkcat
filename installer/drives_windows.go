package main

import (
	"syscall"
	"unsafe"
)

var (
	kernel32           = syscall.NewLazyDLL("kernel32.dll")
	getLogicalDrives   = kernel32.NewProc("GetLogicalDrives")
	getDiskFreeSpaceEx = kernel32.NewProc("GetDiskFreeSpaceExW")
)

func drives() []string {
	mask, _, _ := getLogicalDrives.Call()
	var found []string
	for letter := 'D'; letter <= 'Z'; letter++ {
		if mask&(1<<(letter-'A')) != 0 {
			found = append(found, string(letter)+`:\`)
		}
	}
	return found
}

func freeSpace(path string) (uint64, error) {
	name, err := syscall.UTF16PtrFromString(path)
	if err != nil {
		return 0, err
	}
	var free uint64
	ok, _, err := getDiskFreeSpaceEx.Call(uintptr(unsafe.Pointer(name)), uintptr(unsafe.Pointer(&free)), 0, 0)
	if ok == 0 {
		return 0, err
	}
	return free, nil
}
