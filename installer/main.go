// L'app d'installation de Inkcat : un seul programme pour Windows, Mac et Linux, sans rien à installer. Il ouvre une
// page dans le navigateur (page/), servie par lui-même sur cet ordinateur seulement, et s'arrête quand on la ferme.
//
//	reader.go    trouve la Kobo branchée en USB, et ce qu'il y a dessus
//	release.go   les versions publiées sur GitHub, téléchargées et vérifiées (signature)
//	install.go   copie une version sur la Kobo, ou l'enlève
//	reader/      ce qui finit l'installation, sur la liseuse
package main

import (
	"crypto/rand"
	"crypto/subtle"
	"embed"
	"encoding/hex"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io/fs"
	"log"
	"net"
	"net/http"
	"os"
	"os/exec"
	"runtime"
	"strings"
	"sync"
	"time"
)

//go:embed page
var pageFiles embed.FS

// Sans nouvelles de la page pendant ce temps, on s'arrête. Un onglet caché n'en donne plus qu'une par minute.
const quietLimit = 3 * time.Minute

type job struct {
	Text    string `json:"text"`
	Percent int    `json:"percent"`
	Running bool   `json:"running"`
	Done    string `json:"done"`  // ce qui vient de finir : install, install-ssh, kobo, inkcat, ssh-on, ssh-off, remove
	Error   string `json:"error"` // en mots simples, montré tel quel
}

type app struct {
	token    string
	host     string
	mutex    sync.Mutex
	job      job
	releases []release
	problem  string // pourquoi la liste des versions manque
	lastSeen time.Time
}

type state struct {
	Reader   *reader   `json:"reader"`
	Releases []release `json:"releases"`
	Problem  string    `json:"problem"`
	Job      job       `json:"job"`
}

func (a *app) state() state {
	a.mutex.Lock()
	defer a.mutex.Unlock()
	a.lastSeen = time.Now()
	s := state{Releases: a.releases, Problem: a.problem, Job: a.job}
	if !a.job.Running { // pendant une copie, on laisse la Kobo tranquille
		s.Reader = findReader()
	}
	return s
}

func (a *app) loadReleases() {
	releases, err := listReleases()
	a.mutex.Lock()
	defer a.mutex.Unlock()
	a.releases, a.problem = releases, ""
	if err != nil {
		a.problem = err.Error()
	}
}

func (a *app) progress(text string, percent int) {
	a.mutex.Lock()
	defer a.mutex.Unlock()
	a.job.Text, a.job.Percent = text, percent
}

// Lance une action en fond, une à la fois.
func (a *app) start(name string, action func() error) error {
	a.mutex.Lock()
	defer a.mutex.Unlock()
	if a.job.Running {
		return errors.New("Something is already running")
	}
	a.job = job{Running: true, Text: "Starting…"}
	go func() {
		err := action()
		a.mutex.Lock()
		defer a.mutex.Unlock()
		a.job = job{Done: name}
		if err != nil {
			log.Printf("%s: %v", name, err)
			a.job = job{Error: err.Error()}
		}
	}()
	return nil
}

type order struct {
	Action   string `json:"action"`
	Path     string `json:"path"` // la Kobo que la page montrait
	Version  string `json:"version"`
	SSH      bool   `json:"ssh"`      // avec une première install : le SSH ouvert ou fermé
	Password string `json:"password"` // celui du SSH, quand il s'ouvre
}

func (a *app) run(o order) error {
	switch o.Action {
	case "clear":
		a.mutex.Lock()
		defer a.mutex.Unlock()
		if !a.job.Running {
			a.job = job{}
		}
		return nil
	case "reload":
		go a.loadReleases()
		return nil
	}
	r := findReader()
	if r == nil || r.Path != o.Path {
		return errors.New("The Kobo is not connected any more")
	}
	if !r.Supported {
		return errors.New("Inkcat only works on the Kobo Libra Colour")
	}
	opens := o.Action == "ssh-on" || o.Action == "install" && r.Inkcat == "" && o.SSH && !r.SSH
	if opens && (len(o.Password) < 8 || strings.ContainsAny(o.Password, "\r\n")) {
		return errors.New("The SSH password needs 8 characters or more")
	}
	switch o.Action {
	case "install":
		a.mutex.Lock()
		var chosen *release
		for i := range a.releases {
			if a.releases[i].Version == o.Version {
				chosen = &a.releases[i]
			}
		}
		a.mutex.Unlock()
		if chosen == nil {
			return errors.New("This version does not exist")
		}
		name := "install"
		if opens {
			name = "install-ssh"
		}
		return a.start(name, func() error {
			p, err := chosen.download(a.progress)
			if err != nil {
				return err
			}
			if err := install(r, p, a.progress); err != nil || r.Inkcat != "" {
				return err
			}
			return useSSH(r, o.SSH, o.Password)
		})
	case "kobo":
		return a.start("kobo", func() error { return useKobo(r) })
	case "inkcat":
		return a.start("inkcat", func() error { return useInkcat(r) })
	case "ssh-on":
		return a.start("ssh-on", func() error { return useSSH(r, true, o.Password) })
	case "ssh-off":
		return a.start("ssh-off", func() error { return useSSH(r, false, "") })
	case "remove":
		return a.start("remove", func() error { return remove(r) })
	}
	return errors.New("Unknown action")
}

// Seule notre page peut nous parler : le bon nom d'hôte (contre un site qui se fait passer pour nous) et le jeton,
// qui n'est que dans l'adresse ouverte.
func (a *app) allowed(r *http.Request) bool {
	token := r.Header.Get("X-Token")
	return r.Host == a.host && subtle.ConstantTimeCompare([]byte(token), []byte(a.token)) == 1
}

func (a *app) handler() http.Handler {
	files, _ := fs.Sub(pageFiles, "page")
	mux := http.NewServeMux()
	static := http.FileServerFS(files)
	mux.HandleFunc("GET /", func(w http.ResponseWriter, r *http.Request) {
		if r.Host != a.host {
			http.Error(w, "not here", http.StatusForbidden)
			return
		}
		w.Header().Set("Content-Security-Policy", "default-src 'self'; frame-ancestors 'none'")
		w.Header().Set("Referrer-Policy", "no-referrer")
		static.ServeHTTP(w, r)
	})
	mux.HandleFunc("GET /api/state", func(w http.ResponseWriter, r *http.Request) {
		if !a.allowed(r) {
			http.Error(w, "not allowed", http.StatusForbidden)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		w.Header().Set("Cache-Control", "no-store")
		json.NewEncoder(w).Encode(a.state())
	})
	mux.HandleFunc("POST /api/run", func(w http.ResponseWriter, r *http.Request) {
		var o order
		if !a.allowed(r) {
			http.Error(w, "not allowed", http.StatusForbidden)
		} else if json.NewDecoder(http.MaxBytesReader(w, r.Body, 4096)).Decode(&o) != nil {
			http.Error(w, "bad request", http.StatusBadRequest)
		} else if err := a.run(o); err != nil {
			http.Error(w, err.Error(), http.StatusConflict)
		}
	})
	return mux
}

func openBrowser(url string) error {
	switch runtime.GOOS {
	case "windows":
		return exec.Command("rundll32", "url.dll,FileProtocolHandler", url).Start()
	case "darwin":
		return exec.Command("open", url).Start()
	}
	return exec.Command("xdg-open", url).Start()
}

func main() {
	browser := flag.Bool("browser", true, "open the page in the browser")
	flag.Parse()
	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		log.Fatal(err)
	}
	secret := make([]byte, 16)
	rand.Read(secret)
	a := &app{token: hex.EncodeToString(secret), host: listener.Addr().String(), lastSeen: time.Now()}
	go a.loadReleases()
	go func() {
		for range time.Tick(10 * time.Second) {
			a.mutex.Lock()
			quiet := !a.job.Running && time.Since(a.lastSeen) > quietLimit
			a.mutex.Unlock()
			if quiet {
				os.Exit(0)
			}
		}
	}()
	// Le jeton après # : le navigateur ne l'envoie à personne.
	url := fmt.Sprintf("http://%s/#%s", a.host, a.token)
	fmt.Printf("Inkcat installer\n\nOpen this page if your browser did not:\n%s\n\nClose the page, or press Ctrl+C, to stop.\n", url)
	if *browser {
		if err := openBrowser(url); err != nil {
			log.Printf("browser: %v", err)
		}
	}
	log.Fatal(http.Serve(listener, a.handler()))
}
