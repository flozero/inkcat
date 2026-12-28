package main

import (
	"archive/zip"
	"bytes"
	"errors"
	"hash/crc32"
	"io"
	"log"
	"os"
	"path/filepath"
	"slices"
	"strings"
)

var (
	errWrite = errors.New("Cannot write on the Kobo. Is it still connected?")
	errBusy  = errors.New("The Kobo has not finished its last update. Eject it, restart it, wait two minutes, then try again")
	errSpace = errors.New("There is not enough space on the Kobo")
)

// Appelée avant chaque changement sur la Kobo ; les essais y coupent la copie.
var beforeChange = func() error { return nil }

// Écrit à côté, puis renomme : jamais un fichier à moitié. Sync : l'écriture est finie quand on le dit.
func write(path string, content io.Reader) error {
	if err := beforeChange(); err != nil {
		return err
	}
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return err
	}
	file, err := os.Create(path + ".part")
	if err != nil {
		return err
	}
	_, err = io.Copy(file, content)
	if err == nil {
		err = file.Sync()
	}
	if closed := file.Close(); err == nil {
		err = closed
	}
	if err != nil {
		os.Remove(path + ".part")
		return err
	}
	if err := os.Rename(path+".part", path); err != nil {
		return err
	}
	if folder, err := os.Open(filepath.Dir(path)); err == nil { // le nouveau nom aussi (Windows ne sait pas : il écrit tout de suite)
		folder.Sync()
		folder.Close()
	}
	return nil
}

// boot.sh est entier : sa dernière ligne est là. Débranchée pendant une copie, il a pu rester vide.
func complete(r *reader) bool {
	data, err := os.ReadFile(r.inkcat("boot.sh"))
	return err == nil && bytes.Contains(data, []byte("\n# fin de boot.sh"))
}

// Le même fichier est déjà là : ne pas le réécrire, une coupure pourrait le vider.
func same(file *zip.File, path string) bool {
	here, err := os.ReadFile(path)
	if err != nil || uint64(len(here)) != file.UncompressedSize64 {
		return false
	}
	return crc32.ChecksumIEEE(here) == file.CRC32
}

func setFlag(path string) error { return write(path, strings.NewReader("")) }

func unpack(file *zip.File, path string) error {
	if same(file, path) {
		return nil
	}
	content, err := file.Open()
	if err != nil {
		return err
	}
	defer content.Close()
	return write(path, content) // le zip vérifie aussi la somme de chaque fichier
}

// Copie une version. L'ordre compte : débranchée à n'importe quel moment, la Kobo démarre toujours, sur ce qu'elle
// avait avant.
//   - Inkcat n'y est pas (ou n'a pas marché, ou son boot.sh n'est pas entier) : tout, puis boot.sh (sans lui, le rcS changé lance l'interface de Kobo), puis KoboRoot.tgz ;
//   - Inkcat y est : comme une mise à jour, dans update/next ; boot.sh la mettra en place, et garde celle d'avant.
func install(r *reader, p *inkcatPackage, progress func(string, int)) error {
	present := complete(r) && exists(r.inkcat("start.sh")) && r.Trouble == ""
	for _, name := range []string{"trial", "undo", "failed", "install-next", "install-previous"} {
		if present && exists(r.inkcat("update/"+name)) {
			return errBusy
		}
	}
	var needed uint64 = 20 << 20
	files := slices.Concat(p.version, p.base)
	for _, file := range files {
		needed += file.UncompressedSize64
	}
	if free, err := freeSpace(r.Path); err == nil && free < needed {
		return errSpace
	}

	folder := ""
	if present {
		folder = "update/next/"
		for _, name := range []string{"update/ready", "update/release", "update/next"} {
			if err := os.RemoveAll(r.inkcat(name)); err != nil {
				return failed(err)
			}
		}
	} else if err := removeAll(r.inkcat("boot.sh"), r.inkcat("update")); err != nil {
		return failed(err)
	}
	for i, file := range p.version {
		progress("Copying to the Kobo…", 50+i*45/len(p.version))
		if err := unpack(file, r.inkcat(folder+p.name(file))); err != nil {
			return failed(err)
		}
	}
	progress("Finishing…", 95)
	steps := []func() error{
		func() error { return removeAll(r.inkcat("install.log"), r.inkcat("use-nickel")) },
	}
	if present {
		steps = append(steps, func() error { return setFlag(r.inkcat("update/install-next")) })
	} else {
		steps = append(steps, func() error { return setFlag(r.inkcat("first-boot")) })
	}
	for _, file := range p.base { // boot.sh en dernier
		if p.name(file) != "boot.sh" {
			steps = append(steps, func() error { return unpack(file, r.inkcat(p.name(file))) })
		}
	}
	for _, file := range p.base {
		if p.name(file) == "boot.sh" {
			steps = append(steps, func() error { return unpack(file, r.inkcat("boot.sh")) })
		}
	}
	steps = append(steps,
		func() error { return setFlag(r.inkcat("installing")) },
		func() error { return unpack(p.koboRoot, r.kobo("KoboRoot.tgz")) })
	for _, step := range steps {
		if err := step(); err != nil {
			return failed(err)
		}
	}
	return nil
}

func failed(err error) error {
	log.Print(err)
	return errWrite
}

func removeAll(paths ...string) error {
	for _, path := range paths {
		if err := beforeChange(); err != nil {
			return err
		}
		if err := os.RemoveAll(path); err != nil {
			return err
		}
	}
	return nil
}

// La liseuse démarre sur l'interface de Kobo, jusqu'à useInkcat.
func useKobo(r *reader) error {
	if err := setFlag(r.inkcat("use-nickel")); err != nil {
		return failed(err)
	}
	return nil
}

func useInkcat(r *reader) error {
	if err := removeAll(r.inkcat("use-nickel")); err != nil {
		return failed(err)
	}
	return nil
}

// Le SSH de Kobo (/etc/init.d/ssh) : il s'ouvre au démarrage si .kobo/ssh-enabled est là. Le mot de passe, dans
// .kobo/ssh-password, est mis puis effacé au démarrage (tools/boot/start.sh). Fermé, il est oublié.
func useSSH(r *reader, on bool, password string) error {
	secret := r.kobo("ssh-password")
	if on && password != "" {
		if err := write(secret, strings.NewReader(password+"\n")); err != nil {
			return failed(err)
		}
	}
	if !on {
		if err := removeAll(secret); err != nil {
			return failed(err)
		}
	}
	from, to := r.kobo("ssh-enabled"), r.kobo("ssh-disabled")
	if on {
		from, to = to, from
	}
	if err := setFlag(to); err != nil {
		return failed(err)
	}
	if err := removeAll(from); err != nil {
		return failed(err)
	}
	return nil
}

// Enlève Inkcat : boot.sh d'abord, sans lui le rcS changé lance l'interface de Kobo et laisse ses mises à jour
// s'installer. data/ reste : la progression, les notes, les réglages.
func remove(r *reader) error {
	if exists(r.inkcat("installing")) { // copié, pas encore installé
		if err := removeAll(r.kobo("KoboRoot.tgz")); err != nil {
			return failed(err)
		}
	}
	if err := removeAll(r.kobo("ssh-password"), r.inkcat("boot.sh")); err != nil {
		return failed(err)
	}
	entries, err := os.ReadDir(r.inkcat(""))
	if err != nil {
		return failed(err)
	}
	for _, entry := range entries {
		if strings.EqualFold(entry.Name(), "data") {
			continue
		}
		if err := removeAll(r.inkcat(entry.Name())); err != nil {
			return failed(err)
		}
	}
	return nil
}
