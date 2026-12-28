package main

import (
	"archive/tar"
	"archive/zip"
	"bytes"
	"compress/gzip"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/sha256"
	"crypto/x509"
	"encoding/base64"
	"encoding/pem"
	"errors"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

const libra = "N428000000000,4.9.77,4.45.23697,4.9.77,4.9.77,00000000-0000-0000-0000-000000000390"

func put(t *testing.T, path, text string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, []byte(text), 0o644); err != nil {
		t.Fatal(err)
	}
}

func newReader(t *testing.T) *reader {
	drive := t.TempDir()
	put(t, filepath.Join(drive, ".kobo/version"), libra)
	put(t, filepath.Join(drive, "Books/mine.epub"), "mine")
	return readReader(drive)
}

// Un boot.sh entier : sa dernière ligne le dit.
func bootScript(version string) string { return version + "\n# fin de boot.sh\n" }

// Un paquet signé avec une clé d'essai.
func pack(t *testing.T, version string, extra map[string]string) ([]byte, string) {
	t.Helper()
	files := map[string]string{
		"info.json": `{"version":"` + version + `","notes":"• test"}`, "KoboRoot.tgz": "root " + version,
		"version/version": version + "\n", "version/start.sh": version, "version/bin/home": version,
		"base/boot.sh": bootScript(version), "base/recovery/bootmenu": version,
	}
	for name, text := range extra {
		files[name] = text
	}
	var data bytes.Buffer
	archive := zip.NewWriter(&data)
	for name, text := range files {
		file, _ := archive.Create(name)
		io.WriteString(file, text)
	}
	archive.Close()
	key, _ := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	der, _ := x509.MarshalPKIXPublicKey(&key.PublicKey)
	real := publicKey
	publicKey = base64.StdEncoding.EncodeToString(der)
	t.Cleanup(func() { publicKey = real })
	hash := sha256.Sum256(data.Bytes())
	signature, _ := ecdsa.SignASN1(rand.Reader, key, hash[:])
	return data.Bytes(), base64.StdEncoding.EncodeToString(signature) + "\n"
}

func open(t *testing.T, version string) *inkcatPackage {
	t.Helper()
	data, signature := pack(t, version, nil)
	p, err := openPackage(data, signature, version)
	if err != nil {
		t.Fatal(err)
	}
	return p
}

func quiet(string, int) {}

func want(t *testing.T, r *reader, files map[string]string) {
	t.Helper()
	for name, text := range files {
		data, err := os.ReadFile(filepath.Join(r.Path, name))
		if text == "-" && err == nil {
			t.Errorf("%s is still there", name)
		} else if text != "-" && string(data) != text {
			t.Errorf("%s = %q, want %q", name, data, text)
		}
	}
}

func TestKeyIsTheOneOnTheReader(t *testing.T) {
	header, err := os.ReadFile("../apps/update/key.h")
	if err != nil {
		t.Fatal(err)
	}
	var text string
	for _, line := range regexp.MustCompile(`"([^"]*)"`).FindAllStringSubmatch(string(header), -1) {
		text += strings.ReplaceAll(line[1], `\n`, "\n")
	}
	block, _ := pem.Decode([]byte(text))
	if block == nil || base64.StdEncoding.EncodeToString(block.Bytes) != publicKey {
		t.Fatal("not the key of apps/update/key.h")
	}
}

func TestOnlyTheLibraColour(t *testing.T) {
	for version, supported := range map[string]bool{
		libra: true,
		strings.Replace(libra, "N428", "N428B", 1): true,
		strings.Replace(libra, "N428", "N367", 1):  false,
		strings.Replace(libra, "390", "393", 1):    false,
		"N428":                                     false,
	} {
		drive := t.TempDir()
		put(t, filepath.Join(drive, ".kobo/version"), version+"\n")
		if r := readReader(drive); r == nil || r.Supported != supported {
			t.Errorf("%s: %+v", version, r)
		}
	}
	if readReader(t.TempDir()) != nil {
		t.Error("an ordinary drive is not a Kobo")
	}
}

func TestPackageRefused(t *testing.T) {
	data, signature := pack(t, "v1", nil)
	changed := bytes.Clone(data)
	changed[len(changed)/2]++
	if _, err := openPackage(changed, signature, "v1"); err == nil {
		t.Error("changed after signing")
	}
	if _, err := openPackage(data, "", "v1"); err == nil {
		t.Error("no signature")
	}
	if _, err := openPackage(data, signature, "v2"); err == nil {
		t.Error("another version under this name")
	}
	for _, name := range []string{"version/../../evil", "/evil", "other/file"} {
		data, signature := pack(t, "v1", map[string]string{name: "x"})
		if _, err := openPackage(data, signature, "v1"); err == nil {
			t.Errorf("%s accepted", name)
		}
	}
}

func TestFirstInstall(t *testing.T) {
	r := newReader(t)
	if err := install(r, open(t, "v1"), quiet); err != nil {
		t.Fatal(err)
	}
	want(t, r, map[string]string{
		".adds/kobo-os/start.sh": "v1", ".adds/kobo-os/bin/home": "v1", ".adds/kobo-os/boot.sh": bootScript("v1"),
		".adds/kobo-os/recovery/bootmenu": "v1", ".adds/kobo-os/first-boot": "", ".adds/kobo-os/update/install-next": "-",
		".kobo/KoboRoot.tgz": "root v1", "Books/mine.epub": "mine",
	})
	if r = readReader(r.Path); r.Inkcat != "v1" || !r.Pending {
		t.Errorf("%+v", r)
	}
}

// v1 qui tourne : ce que start.sh laisse après un bon démarrage.
func running(t *testing.T) *reader {
	r := newReader(t)
	if err := install(r, open(t, "v1"), quiet); err != nil {
		t.Fatal(err)
	}
	os.Remove(r.kobo("KoboRoot.tgz"))
	os.Remove(r.inkcat("installing"))
	os.Remove(r.inkcat("first-boot"))
	put(t, r.inkcat("data/progress"), "page 12")
	return readReader(r.Path)
}

func TestUpdate(t *testing.T) {
	r := running(t)
	if err := useKobo(r); err != nil {
		t.Fatal(err)
	}
	if err := install(r, open(t, "v2"), quiet); err != nil {
		t.Fatal(err)
	}
	want(t, r, map[string]string{
		".adds/kobo-os/start.sh": "v1", ".adds/kobo-os/update/next/start.sh": "v2", ".adds/kobo-os/update/install-next": "",
		".adds/kobo-os/boot.sh": bootScript("v2"), ".adds/kobo-os/use-nickel": "-", ".adds/kobo-os/first-boot": "-",
		".adds/kobo-os/data/progress": "page 12",
	})
	if err := install(readReader(r.Path), open(t, "v3"), quiet); err != errBusy {
		t.Errorf("an update is waiting: %v", err)
	}
}

func TestAfterAFailure(t *testing.T) {
	r := running(t)
	put(t, r.inkcat("use-nickel"), "")
	put(t, r.inkcat("update/trial"), "boot\n")
	put(t, r.inkcat("update/log"), "2026-12-27 10:00:00 l'accueil n'a jamais tenu : retour à l'interface de Kobo\n")
	r = readReader(r.Path)
	if r.Trouble == "" {
		t.Fatal("the failure is not shown")
	}
	if err := install(r, open(t, "v2"), quiet); err != nil {
		t.Fatal(err)
	}
	want(t, r, map[string]string{
		".adds/kobo-os/start.sh": "v2", ".adds/kobo-os/first-boot": "", ".adds/kobo-os/update/trial": "-",
		".adds/kobo-os/use-nickel": "-", ".adds/kobo-os/data/progress": "page 12",
	})
	if r = readReader(r.Path); r.Trouble != "" {
		t.Error("still in trouble")
	}
	put(t, r.inkcat("install.log"), "2026-12-27 10:00:00 stopped: unknown startup script\n")
	if r = readReader(r.Path); r.Trouble != "unknown startup script" {
		t.Errorf("trouble: %q", r.Trouble)
	}
}

func TestRemove(t *testing.T) {
	r := running(t)
	if err := remove(r); err != nil {
		t.Fatal(err)
	}
	want(t, r, map[string]string{".adds/kobo-os/boot.sh": "-", ".adds/kobo-os/bin/home": "-", ".adds/kobo-os/data/progress": "page 12", "Books/mine.epub": "mine"})
	if r = readReader(r.Path); r.Inkcat != "" {
		t.Error("still there")
	}
	r = newReader(t)
	install(r, open(t, "v1"), quiet)
	if err := remove(r); err != nil || exists(r.kobo("KoboRoot.tgz")) {
		t.Error("removed before the restart: KoboRoot.tgz must go too")
	}
}

// Débranchée pendant qu'il était écrit, boot.sh est resté vide : tout est réinstallé, même avec une mise à jour en attente.
func TestEmptyBootScript(t *testing.T) {
	r := running(t)
	put(t, r.inkcat("data/progress"), "page 12")
	if err := install(r, open(t, "v2"), quiet); err != nil {
		t.Fatal(err)
	}
	put(t, r.inkcat("boot.sh"), "")
	if err := install(readReader(r.Path), open(t, "v3"), quiet); err != nil {
		t.Fatal(err)
	}
	want(t, r, map[string]string{
		".adds/kobo-os/start.sh": "v3", ".adds/kobo-os/boot.sh": bootScript("v3"), ".adds/kobo-os/first-boot": "",
		".adds/kobo-os/update/install-next": "-", ".adds/kobo-os/data/progress": "page 12",
	})
}

func TestSSH(t *testing.T) {
	r := running(t)
	put(t, r.kobo("ssh-disabled"), "To enable ssh:")
	for _, on := range []bool{true, false, true} {
		if err := useSSH(r, on, "my password"); err != nil {
			t.Fatal(err)
		}
		password := "-"
		if on {
			password = "my password\n"
		}
		want(t, r, map[string]string{".kobo/ssh-password": password})
		if exists(r.kobo("ssh-enabled")) != on || exists(r.kobo("ssh-disabled")) == on || readReader(r.Path).SSH != on {
			t.Errorf("ssh should be %v", on)
		}
	}
}

// Débranchée avant chacun des changements : ce que boot.sh trouverait est toujours une version entière.
func TestCutEverywhere(t *testing.T) {
	cut := errors.New("cut")
	t.Cleanup(func() { beforeChange = func() error { return nil } })
	version := func(r *reader, folder string) string {
		start, _ := os.ReadFile(r.inkcat(folder + "start.sh"))
		home, _ := os.ReadFile(r.inkcat(folder + "bin/home"))
		if string(start) != string(home) {
			return "mixed"
		}
		return string(start)
	}
	for name, action := range map[string]func(*reader, *inkcatPackage) error{
		"first":  func(r *reader, p *inkcatPackage) error { return install(r, p, quiet) },
		"update": func(r *reader, p *inkcatPackage) error { return install(r, p, quiet) },
		"failed": func(r *reader, p *inkcatPackage) error { r.Trouble = "x"; return install(r, p, quiet) },
		"remove": func(r *reader, p *inkcatPackage) error { return remove(r) },
	} {
		for steps := 0; ; steps++ {
			beforeChange = func() error { return nil }
			r := newReader(t)
			if name != "first" {
				r = running(t)
			}
			p := open(t, "v2")
			left := steps
			beforeChange = func() error {
				if left == 0 {
					return cut
				}
				left--
				return nil
			}
			err := action(r, p)
			if exists(r.inkcat("boot.sh")) {
				if v := version(r, ""); v != "v1" && v != "v2" {
					t.Errorf("%s, cut at %d: %q", name, steps, v)
				}
			}
			if exists(r.inkcat("update/install-next")) && version(r, "update/next/") != "v2" {
				t.Errorf("%s, cut at %d: next is not complete", name, steps)
			}
			if exists(r.kobo("KoboRoot.tgz")) && !exists(r.inkcat("boot.sh")) {
				t.Errorf("%s, cut at %d: KoboRoot.tgz alone", name, steps)
			}
			if err == nil {
				t.Logf("%s: cut at %d steps", name, steps)
				break
			}
		}
	}
}

func TestOnlyOurPage(t *testing.T) {
	t.Setenv("INKCAT_DRIVE", newReader(t).Path)
	a := &app{token: "secret"}
	server := httptest.NewServer(a.handler())
	defer server.Close()
	a.host = strings.TrimPrefix(server.URL, "http://")
	ask := func(token, host string) int {
		request, _ := http.NewRequest("GET", server.URL+"/api/state", nil)
		request.Header.Set("X-Token", token)
		request.Host = host
		response, err := http.DefaultClient.Do(request)
		if err != nil {
			t.Fatal(err)
		}
		response.Body.Close()
		return response.StatusCode
	}
	if ask("secret", a.host) != 200 || ask("", a.host) != 403 || ask("secret", "evil.example") != 403 {
		t.Error("someone else can talk to us")
	}
}

// Le vrai paquet de « tools/release package », s'il est là.
func TestRealPackage(t *testing.T) {
	found, _ := filepath.Glob("../build/package/inkcat-*.zip")
	if len(found) == 0 {
		t.Skip("no package")
	}
	archive, err := zip.OpenReader(found[0])
	if err != nil {
		t.Fatal(err)
	}
	defer archive.Close()
	root, err := archive.Open("KoboRoot.tgz")
	if err != nil {
		t.Fatal(err)
	}
	unzipped, err := gzip.NewReader(root)
	if err != nil {
		t.Fatal(err)
	}
	for files := tar.NewReader(unzipped); ; {
		header, err := files.Next()
		if err == io.EOF {
			break
		}
		if err != nil {
			t.Fatal(err)
		}
		if header.Uid != 0 || !strings.HasPrefix(header.Name, "./usr/local/inkcat/") && header.Name != "./etc/udev/rules.d/99-inkcat.rules" {
			t.Errorf("%s, uid %d", header.Name, header.Uid)
		}
	}
}
