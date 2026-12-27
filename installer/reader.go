package main

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

// Une Kobo branchée en USB : sa mémoire est un disque, avec .kobo/version dessus.
type reader struct {
	Path      string `json:"path"`
	Supported bool   `json:"supported"`
	Inkcat    string `json:"inkcat"`    // la version de Inkcat dessus ("" sans)
	KoboFirst bool   `json:"koboFirst"` // Inkcat est là, mais la liseuse démarre sur l'interface de Kobo
	Pending   bool   `json:"pending"`   // copié, mais la liseuse n'a pas encore redémarré
	SSH       bool   `json:"ssh"`       // le SSH de Kobo est ouvert
	Trouble   string `json:"trouble"`   // la dernière installation n'a pas marché
}

const inkcatFolder = ".adds/kobo-os"

func (r *reader) kobo(name string) string { return filepath.Join(r.Path, ".kobo", name) }
func (r *reader) inkcat(name string) string {
	return filepath.Join(r.Path, inkcatFolder, filepath.FromSlash(name))
}

func exists(path string) bool {
	_, err := os.Stat(path)
	return err == nil
}

func firstLine(path string) string {
	data, _ := os.ReadFile(path)
	line, _, _ := strings.Cut(string(data), "\n")
	return strings.TrimSpace(line)
}

// .kobo/version : « numéro de série,…,firmware,…,modèle ». Le numéro de série commence par N428 (N428B aussi) et le
// modèle finit par 390 : une Libra Colour. Les deux, pour ne jamais toucher à une autre liseuse.
var libraColour = regexp.MustCompile(`^N428[^,]*,.*,0{8}-0{4}-0{4}-0{4}-0{9}390$`)

func readReader(path string) *reader {
	r := &reader{Path: path}
	version := firstLine(r.kobo("version"))
	if version == "" {
		return nil
	}
	r.Supported = libraColour.MatchString(version)
	if exists(r.inkcat("boot.sh")) {
		r.Inkcat = firstLine(r.inkcat("version"))
		r.KoboFirst = exists(r.inkcat("use-nickel"))
	}
	r.Pending = exists(r.inkcat("installing")) || exists(r.inkcat("update/install-next"))
	r.SSH = exists(r.kobo("ssh-enabled"))
	r.Trouble = trouble(r)
	return r
}

// La fin d'install.log (installer/reader/install.sh), si elle dit un échec ; sinon le retour automatique à
// l'interface de Kobo (boot.sh).
func trouble(r *reader) string {
	data, _ := os.ReadFile(r.inkcat("install.log"))
	lines := strings.Split(strings.TrimSpace(string(data)), "\n")
	if _, why, found := strings.Cut(lines[len(lines)-1], "stopped: "); found {
		return why
	}
	data, _ = os.ReadFile(r.inkcat("update/log"))
	lines = strings.Split(strings.TrimSpace(string(data)), "\n")
	if exists(r.inkcat("use-nickel")) && strings.HasSuffix(lines[len(lines)-1], "retour à l'interface de Kobo") {
		return "the home screen did not start"
	}
	return ""
}

func findReader() *reader {
	for _, drive := range drives() {
		if r := readReader(drive); r != nil {
			return r
		}
	}
	return nil
}
