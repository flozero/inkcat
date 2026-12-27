package main

import (
	"archive/zip"
	"bytes"
	"crypto/ecdsa"
	"crypto/sha256"
	"crypto/x509"
	"encoding/base64"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net/http"
	"path/filepath"
	"strings"
	"time"
)

// Des variables : les essais mettent les leurs (go build -ldflags "-X main.publicKey=… -X main.releasesURL=…").
var (
	releasesURL = "https://api.github.com/repos/flozero/inkcat/releases?per_page=30"
	// La clé publique des mises à jour, la même que apps/update/key.h (vérifié par release_test.go).
	publicKey = "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAE89mjf+F7nff3uLowVX5+bFmCbxUN6Z04CE1Ega1QqCDmi2mTzwII3PJm73ZGpE94XShfCbdwCqhIn0+h8cfMWA=="
)

const maxPackage = 300 << 20

// Une version publiée : inkcat-VERSION.zip et sa signature, faits par « tools/release package ».
type release struct {
	Version string `json:"version"`
	Notes   string `json:"notes"`
	file    string
	size    int64
}

var client = &http.Client{Timeout: 10 * time.Minute}

func get(url string) (*http.Response, error) {
	request, err := http.NewRequest("GET", url, nil)
	if err != nil {
		return nil, err
	}
	request.Header.Set("User-Agent", "inkcat-installer")
	response, err := client.Do(request)
	if err != nil {
		return nil, err
	}
	if response.StatusCode != http.StatusOK {
		response.Body.Close()
		return nil, fmt.Errorf("%s: %s", url, response.Status)
	}
	return response, nil
}

func listReleases() ([]release, error) {
	response, err := get(releasesURL)
	if err != nil {
		log.Print(err)
		return nil, errors.New("Cannot get the list of versions. Check your internet connection")
	}
	defer response.Body.Close()
	var published []struct {
		Body       string `json:"body"`
		Draft      bool   `json:"draft"`
		Prerelease bool   `json:"prerelease"`
		Assets     []struct {
			Name string `json:"name"`
			URL  string `json:"browser_download_url"`
			Size int64  `json:"size"`
		} `json:"assets"`
	}
	if err := json.NewDecoder(io.LimitReader(response.Body, 8<<20)).Decode(&published); err != nil {
		log.Print(err)
		return nil, errors.New("Cannot read the list of versions")
	}
	var found []release
	for _, p := range published {
		if p.Draft || p.Prerelease {
			continue
		}
		for _, asset := range p.Assets {
			name, isZip := strings.CutSuffix(asset.Name, ".zip")
			version, ours := strings.CutPrefix(name, "inkcat-")
			if isZip && ours {
				found = append(found, release{Version: version, Notes: p.Body, file: asset.URL, size: asset.Size})
			}
		}
	}
	if len(found) == 0 {
		return nil, errors.New("No version is published yet")
	}
	return found, nil
}

// Un paquet vérifié, en mémoire.
type inkcatPackage struct {
	Version  string      `json:"version"`
	version  []*zip.File // les fichiers d'une version, sans « version/ » devant
	base     []*zip.File // boot.sh et recovery/, que seul le PC installe
	koboRoot *zip.File
}

func (p *inkcatPackage) name(file *zip.File) string {
	_, name, _ := strings.Cut(file.Name, "/")
	return name
}

func read(url string, limit int64, step func(done int64)) ([]byte, error) {
	response, err := get(url)
	if err != nil {
		return nil, err
	}
	defer response.Body.Close()
	var data bytes.Buffer
	for {
		_, err := io.CopyN(&data, response.Body, 256<<10)
		step(int64(data.Len()))
		if int64(data.Len()) > limit {
			return nil, errors.New("too big")
		}
		if err == io.EOF {
			return data.Bytes(), nil
		}
		if err != nil {
			return nil, err
		}
	}
}

func (r *release) download(progress func(string, int)) (*inkcatPackage, error) {
	failed := errors.New("The download did not finish. Check your internet connection and try again")
	signature, err := read(r.file+".sig", 4096, func(int64) {})
	if err != nil {
		log.Print(err)
		return nil, failed
	}
	data, err := read(r.file, maxPackage, func(done int64) {
		progress("Downloading…", int(done*50/max(r.size, done, 1)))
	})
	if err != nil {
		log.Print(err)
		return nil, failed
	}
	return openPackage(data, string(signature), r.Version)
}

func openPackage(data []byte, signature, version string) (*inkcatPackage, error) {
	bad := errors.New("This version is damaged, or not made by Inkcat. Nothing was changed")
	if !signed(data, signature) {
		return nil, bad
	}
	archive, err := zip.NewReader(bytes.NewReader(data), int64(len(data)))
	if err != nil {
		return nil, bad
	}
	p := &inkcatPackage{}
	for _, file := range archive.File {
		if !filepath.IsLocal(filepath.FromSlash(file.Name)) || strings.HasSuffix(file.Name, "/") {
			return nil, bad
		}
		switch {
		case file.Name == "info.json":
			content, err := file.Open()
			if err != nil || json.NewDecoder(content).Decode(p) != nil {
				return nil, bad
			}
		case file.Name == "KoboRoot.tgz":
			p.koboRoot = file
		case strings.HasPrefix(file.Name, "version/"):
			p.version = append(p.version, file)
		case strings.HasPrefix(file.Name, "base/"):
			p.base = append(p.base, file)
		default:
			return nil, bad
		}
	}
	// La version demandée, pas une autre, plus vieille, qu'on ferait passer pour elle.
	if p.Version != version || p.koboRoot == nil || len(p.version) == 0 || len(p.base) == 0 {
		return nil, bad
	}
	return p, nil
}

func signed(data []byte, signature string) bool {
	der, err := base64.StdEncoding.DecodeString(publicKey)
	if err != nil {
		return false
	}
	key, err := x509.ParsePKIXPublicKey(der)
	if err != nil {
		return false
	}
	ecdsaKey, ok := key.(*ecdsa.PublicKey)
	raw, err := base64.StdEncoding.DecodeString(strings.TrimSpace(signature))
	hash := sha256.Sum256(data)
	return ok && err == nil && ecdsa.VerifyASN1(ecdsaKey, hash[:], raw)
}
