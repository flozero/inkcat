package main

import (
	"os"
	"strings"
	"syscall"
)

// Les disques FAT montés.
func drives() []string {
	if drive := os.Getenv("INKCAT_DRIVE"); drive != "" { // pour les essais
		return []string{drive}
	}
	data, _ := os.ReadFile("/proc/mounts")
	unescape := strings.NewReplacer(`\040`, " ", `\011`, "\t", `\012`, "\n", `\134`, `\`)
	var found []string
	for _, line := range strings.Split(string(data), "\n") {
		if fields := strings.Fields(line); len(fields) > 2 && fields[2] == "vfat" {
			found = append(found, unescape.Replace(fields[1]))
		}
	}
	return found
}

func freeSpace(path string) (uint64, error) {
	var s syscall.Statfs_t
	err := syscall.Statfs(path, &s)
	return s.Bavail * uint64(s.Bsize), err
}
