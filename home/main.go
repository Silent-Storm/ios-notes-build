// The program on his computer: books, training, her world, pictures, and the way to the phone.
// Everything lies in one folder beside it. Nothing leaves the house except the finished books, to his own private Kaggle page, when he presses the button.
package main

import (
	"crypto/rand"
	"embed"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"io"
	"io/fs"
	"log"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"runtime/debug"
	"slices"
	"sort"
	"strconv"
	"strings"
	"sync"
	"time"
)

//go:embed ui seed limits.txt loans.txt train
var inside embed.FS

const version = "1.4.0"

type M = map[string]any

type Who struct {
	Name  string `json:"name"`
	Title string `json:"title"`
	ID    string `json:"id"`
	Look  string `json:"look"`
}

var (
	log_ *os.File
	who  Who
	root string
	mu   sync.Mutex
	st   State
	page = ""
)

type State struct {
	Books       map[string]*Book  `json:"books"`
	Next        int               `json:"next"`
	Brains      []*Brain          `json:"brains"`
	Talk        int               `json:"talk"`  // the brain he talks with here
	Send        int               `json:"send"`  // the brain chosen for the phone
	Words       Words             `json:"words"` // his own two lists
	Profile     map[string]string `json:"profile"`
	LifeIn      bool              `json:"life_in"` // her life file goes into the training
	Sections    []string          `json:"sections"`
	World       []*Thing          `json:"world"`
	Cards       []*Card           `json:"cards"`
	Pics        []*Pic            `json:"pics"`
	Mine        []*Pic            `json:"mine"` // his own pictures
	Prompts     []*Prompt         `json:"prompts"`
	Tail        string            `json:"tail"` // what he always adds to a prompt
	Wishes      []*Wish           `json:"wishes"`
	Auto        bool              `json:"auto"` // what she wished for goes to her at once, without his look
	Phone       Phone             `json:"phone"`
	Kaggle      Kaggle            `json:"kaggle"`
	Job         Job               `json:"job"`
	Months      Months            `json:"months"`
	Exam        string            `json:"exam"`
	Parts       []string          `json:"parts"` // big files offered to the phone
	Release     int64             `json:"release"`
	Threads     int               `json:"threads"`
	Nerve       *Nerve            `json:"nerve"`
	NerveBefore *Nerve            `json:"nerve_before"`
	Swaps       []Swap            `json:"swaps"` // his words instead of theirs, in every book
	Design      Design            `json:"design"`
	SwapBack    string            `json:"swap_back"`
	Names       []string          `json:"names"`   // other ways he is called
	Hide        []string          `json:"hide"`    // names and places he wants to be warned of before the training
	One         string            `json:"one"`     // the one book he writes in now
	CodeIdeas   []string          `json:"codes"`   // codes he made for the book that stand for nothing yet
	Dialect     bool              `json:"dialect"` // words outside his own list are coloured
	Stars       map[string]int    `json:"stars"`   // talks he marked, by what they say
}
type Words struct {
	Ok []string `json:"ok"`
	No []string `json:"no"`
}

func path(p ...string) string { return filepath.Join(append([]string{root}, p...)...) }

func save() {
	b, _ := json.MarshalIndent(st, "", " ")
	writeSafe(path("ملفات البرنامج", "state.json"), b)
}

// A file is never half written: the old one stands until the new one is whole, and yesterday's is kept.
func writeSafe(p string, b []byte) error {
	os.MkdirAll(filepath.Dir(p), 0o755)
	if err := os.WriteFile(p+".new", b, 0o644); err != nil {
		return err
	}
	if strings.HasSuffix(p, ".json") { // on a flash drive nothing stays only in the memory of Windows
		if f, err := os.OpenFile(p+".new", os.O_RDWR, 0); err == nil {
			f.Sync()
			f.Close()
		}
	}
	return os.Rename(p+".new", p)
}

func load() {
	st = State{Books: map[string]*Book{}, Next: 1, Profile: map[string]string{}, Sections: []string{"هي", "بيتها", "خزانتها", "أماكنها", "إكسسواراتها", "شنطها وجزمها", "أغراضها"}, Exam: "السلام عليكم\nكيفك\nوينك\nتعبان\nشو بتعملي\nاشتقتلك\nزهقان\nشو اكلتي\nبدي أنام\nصباح الخير"}
	b, err := os.ReadFile(path("ملفات البرنامج", "state.json"))
	if err == nil && json.Unmarshal(b, &st) != nil {
		if o, e := os.ReadFile(path("ملفات البرنامج", "state.yesterday.json")); e == nil {
			json.Unmarshal(o, &st)
		}
	} else if err == nil {
		os.WriteFile(path("ملفات البرنامج", "state.yesterday.json"), b, 0o644)
	}
	if st.Books == nil {
		st.Books = map[string]*Book{}
	}
	if st.Profile == nil {
		st.Profile = map[string]string{}
	}
	for _, n := range []string{"إكسسواراتها", "شنطها وجزمها", "أغراضها"} {
		if !slices.Contains(st.Sections, n) {
			st.Sections = append(st.Sections, n)
		}
	}
	if len(st.Phone.Key) == 0 {
		k := make([]byte, 32)
		rand.Read(k)
		st.Phone.Key = base64.RawURLEncoding.EncodeToString(k)
	}
	if err != nil { // first time
		if s, e := inside.ReadFile("seed/profile.json"); e == nil {
			json.Unmarshal(s, &st.Profile)
		}
		seedCards()
	}
	nerveFirst()
	if _, e := os.Stat(path("مين هي.txt")); e != nil {
		if s, e := inside.ReadFile("seed/life.txt"); e == nil {
			writeSafe(path("مين هي.txt"), s)
		}
	}
	if st.Job.State == "sending" {
		st.Job.State = "failed"
		st.Job.Say = "البرنامج تسكّر وهو بيبعت. اكبس «درّب» كمان مرة."
	}
}

func seedFile(name string) []byte { b, _ := inside.ReadFile("seed/" + name); return b }

func main() {
	defer func() {
		if e := recover(); e != nil {
			os.WriteFile(filepath.Join(os.TempDir(), "home-error.txt"), []byte(fmt.Sprint(e, "\n", string(debug.Stack()))), 0o644)
			panic(e)
		}
	}()
	json.Unmarshal(seedFile("who.json"), &who)
	exe, _ := os.Executable()
	root = filepath.Join(filepath.Dir(exe), "بيت "+who.Name)
	if v := os.Getenv("HOME_ROOT"); v != "" {
		root = v
	}
	port := 47110
	if already(port) { // it is running: only its window is wanted
		return
	}
	for _, d := range []string{"كتب " + who.Name, "كتب " + who.Name + "/مش جاهز", "العقول", "عالمها", "الصور", "صوري", "أدوات", "الملفات الكبيرة", "نسخ احتياطية", "ملفات البرنامج", "ملفات البرنامج/أشهر"} {
		if err := os.MkdirAll(path(filepath.FromSlash(d)), 0o755); err != nil {
			fatal("ما بقدر أكتب بهالمجلد. انقل البرنامج لمجلد على سطح المكتب أو الفلاشة وافتحه من هناك.")
		}
	}
	if f, err := os.OpenFile(path("ملفات البرنامج", "log.txt"), os.O_CREATE|os.O_WRONLY|os.O_TRUNC, 0o644); err == nil {
		log_ = f
		log.SetOutput(f)
	}
	load()
	keepTwo()
	for _, w := range st.Wishes {
		if w.State == "painting" { // it was closed in the middle
			w.State, w.Why = "new", ""
		}
	}
	tok := make([]byte, 18)
	rand.Read(tok)
	page = base64.RawURLEncoding.EncodeToString(tok)
	if v := os.Getenv("HOME_TOKEN"); v != "" {
		page = v
	}
	l, err := net.Listen("tcp", "127.0.0.1:"+strconv.Itoa(port))
	if err != nil {
		fatal("في برنامج ثاني مستعمل نفس الباب. سكّر الكمبيوتر وافتحه، وجرّب.")
	}
	writeSafe(path("ملفات البرنامج", "window"), []byte(page))
	save()
	go servePhone()
	go followJob()
	go paintLoop()
	go eyeLoop()
	go func() { time.Sleep(300 * time.Millisecond); openWindow(address()) }()
	log.Println("open", address())
	http.Serve(l, routes())
}

func address() string { return "http://127.0.0.1:47110/?k=" + page }

func already(port int) bool {
	c := http.Client{Timeout: time.Second}
	r, err := c.Get(fmt.Sprintf("http://127.0.0.1:%d/alive", port))
	if err != nil {
		return false
	}
	b, _ := io.ReadAll(r.Body)
	r.Body.Close()
	if !strings.HasPrefix(string(b), "home ") {
		return false
	}
	if k, e := os.ReadFile(path("ملفات البرنامج", "window")); e == nil {
		openWindow(fmt.Sprintf("http://127.0.0.1:%d/?k=%s", port, k))
	}
	return true
}

type act func(q M, r *http.Request) (any, error)

func say(s string) error { return fmt.Errorf("%s", s) }

func str(q M, k string) string { v, _ := q[k].(string); return v }
func num(q M, k string) int    { v, _ := q[k].(float64); return int(v) }
func yes(q M, k string) bool   { v, _ := q[k].(bool); return v }

func routes() http.Handler {
	mux := http.NewServeMux()
	ui, _ := fs.Sub(inside, "ui")
	allowed := func(r *http.Request) bool {
		if h := r.Host; h != "127.0.0.1:47110" { // another web page cannot reach in under a different name
			return false
		}
		if r.URL.Query().Get("k") == page {
			return true
		}
		c, err := r.Cookie("home")
		return err == nil && c.Value == page
	}
	mux.HandleFunc("/alive", func(w http.ResponseWriter, r *http.Request) { fmt.Fprint(w, "home "+version) })
	mux.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		if !allowed(r) {
			http.Error(w, "افتح البرنامج من أيقونته", 403)
			return
		}
		http.SetCookie(w, &http.Cookie{Name: "home", Value: page, Path: "/", HttpOnly: true, SameSite: http.SameSiteStrictMode})
		w.Header().Set("Cache-Control", "no-store")
		w.Header().Set("Content-Security-Policy", "default-src 'self' 'unsafe-inline' data: blob:")
		if r.URL.Path == "/maker.html" { // the maker alone may speak to Gemini, with his own key, when he presses its button
			w.Header().Set("Content-Security-Policy", "default-src 'self' 'unsafe-inline' data: blob:; connect-src 'self' https://generativelanguage.googleapis.com")
		}
		http.FileServer(http.FS(ui)).ServeHTTP(w, r)
	})
	mux.HandleFunc("/file/", func(w http.ResponseWriter, r *http.Request) {
		if !allowed(r) {
			http.Error(w, "", 403)
			return
		}
		serveFile(w, r)
	})
	mux.HandleFunc("/up/", func(w http.ResponseWriter, r *http.Request) {
		if !allowed(r) || r.Method != "POST" || r.Header.Get("X-Home") == "" {
			http.Error(w, "", 403)
			return
		}
		v, err := upload(strings.TrimPrefix(r.URL.Path, "/up/"), r)
		answer(w, v, err)
	})
	mux.HandleFunc("/do/", func(w http.ResponseWriter, r *http.Request) {
		if !allowed(r) || r.Method != "POST" || r.Header.Get("X-Home") == "" {
			http.Error(w, "", 403)
			return
		}
		f, ok := acts[strings.TrimPrefix(r.URL.Path, "/do/")]
		if !ok {
			http.Error(w, "", 404)
			return
		}
		q := M{}
		json.NewDecoder(io.LimitReader(r.Body, 64<<20)).Decode(&q)
		defer func() {
			if e := recover(); e != nil {
				log.Println("panic", e, string(debug.Stack()))
				answer(w, nil, say("صار خطأ بالبرنامج. انكتب بملف log.txt، وما ضاع إشي."))
			}
		}()
		v, err := f(q, r)
		answer(w, v, err)
	})
	return mux
}

func answer(w http.ResponseWriter, v any, err error) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	if err != nil {
		json.NewEncoder(w).Encode(M{"error": err.Error()})
		return
	}
	if v == nil {
		v = M{}
	}
	json.NewEncoder(w).Encode(v)
}

var acts = map[string]act{}

func init() {
	acts["all"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		life, _ := os.ReadFile(path("مين هي.txt"))
		return M{"who": who, "version": version, "books": bookList(), "brains": st.Brains, "talk": st.Talk, "send": st.Send, "words": st.Words, "fixed": fixedWords(), "profile": st.Profile,
			"life": string(life), "life_in": st.LifeIn, "sections": st.Sections, "world": st.World, "cards": st.Cards, "pics": st.Pics, "wishes": st.Wishes, "mine": st.Mine, "prompts": st.Prompts, "tail": st.Tail, "eye": eyeView(), "auto": st.Auto, "disk": diskView(), "job": st.Job, "kaggle": M{"user": st.Kaggle.User, "on": st.Kaggle.Key != ""},
			"phone": phoneView(), "exam": st.Exam, "tools": toolsView(), "options": options, "paint": paintView(), "months": monthsView(), "root": root, "swaps": st.Swaps, "swap_back": st.SwapBack != "", "design": designView(), "one": st.One, "codes": codesView(), "dialect": st.Dialect}, nil
	}
	acts["profile"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		for k, v := range q["fields"].(M) {
			st.Profile[k], _ = v.(string)
		}
		save()
		return nil, nil
	}
	acts["life"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if v, ok := q["in"].(bool); ok {
			st.LifeIn = v
			save()
		}
		if v, ok := q["text"].(string); ok {
			return nil, writeSafe(path("مين هي.txt"), []byte(v))
		}
		return nil, nil
	}
	acts["words"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		word, list := strings.TrimSpace(str(q, "word")), str(q, "list")
		if word == "" {
			return nil, say("اكتب كلمة أو جملة.")
		}
		at := &st.Words.Ok
		if list == "no" {
			at = &st.Words.No
		}
		if yes(q, "remove") {
			for i, w := range *at {
				if w == word {
					*at = append((*at)[:i], (*at)[i+1:]...)
					break
				}
			}
		} else {
			if list == "ok" && describesAct(word) {
				return nil, say("هاي وصف جنسي صريح، وهاد الحد الوحيد اللي ما بينفتح من هون.")
			}
			for _, w := range *at {
				if w == word {
					return M{"words": st.Words}, nil
				}
			}
			*at = append(*at, word)
		}
		save()
		return M{"words": st.Words}, nil
	}
	acts["try"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		why := barred(str(q, "text"))
		return M{"passes": why == "", "why": why}, nil
	}
	acts["exam"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		st.Exam = str(q, "text")
		save()
		return nil, nil
	}
	acts["folder"] = func(q M, r *http.Request) (any, error) {
		p := map[string]string{"books": path("كتب " + who.Name), "brains": path("العقول"), "root": root, "pics": path("الصور")}[str(q, "which")]
		if p == "" {
			return nil, say("ما في مجلد")
		}
		openFolder(p)
		return nil, nil
	}
	acts["quit"] = func(q M, r *http.Request) (any, error) {
		go func() { time.Sleep(300 * time.Millisecond); stopTools(); os.Exit(0) }()
		return nil, nil
	}
}

func serveFile(w http.ResponseWriter, r *http.Request) {
	p := strings.TrimPrefix(r.URL.Path, "/file/")
	if p == "face" {
		b, _ := os.ReadFile(facePath())
		if len(b) == 0 {
			b = seedFile("face.png")
		}
		w.Header().Set("Cache-Control", "no-store")
		w.Write(b)
		return
	}
	kind, name, _ := strings.Cut(p, "/")
	if kind == "design" { // a folder of the designer, and a file in it
		d, f := filepath.Split(filepath.FromSlash(name))
		d = filepath.Clean(d)
		if d != filepath.Base(d) || strings.HasPrefix(d, ".") || f == "" || strings.HasPrefix(f, ".") {
			http.Error(w, "", 404)
			return
		}
		http.ServeFile(w, r, path("المصمم", d, f))
		return
	}
	dir := map[string]string{"world": "عالمها", "pics": "الصور", "mine": "صوري", "refs": "ملفات البرنامج/مرفقات", "brains": "العقول"}[kind]
	if dir == "" || name != filepath.Base(name) || strings.HasPrefix(name, ".") {
		http.Error(w, "", 404)
		return
	}
	http.ServeFile(w, r, path(filepath.FromSlash(dir), name))
}

var badName = regexp.MustCompile(`[\\/:*?"<>|\x00-\x1f]`)

func cleanName(s string) string {
	s = strings.Trim(badName.ReplaceAllString(s, " "), " .")
	if r := []rune(s); len(r) > 60 {
		s = string(r[:60])
	}
	return strings.TrimSpace(s)
}

func newest[T any](a []T, less func(x, y T) bool) []T {
	sort.SliceStable(a, func(i, j int) bool { return less(a[i], a[j]) })
	return a
}
