package main

import (
	"crypto/aes"
	"crypto/cipher"
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

// The way to the phone, inside the house only. Everything on it is locked with a key that travels once, in the square code.
type Phone struct {
	Key     string `json:"key"`
	Seen    int64  `json:"seen"`
	App     string `json:"app"`
	Brain   int    `json:"brain"`
	Got     int64  `json:"got"` // the release it has
	Held    []any  `json:"held"`
	Backup  int64  `json:"backup"`
	Left    int    `json:"left"`    // pictures she still has ready
	Refused string `json:"refused"` // a brain that did not pass on the phone, and why
}

const phonePort = 47111

type item struct {
	ID   string `json:"id"`
	Kind string `json:"kind"`
	Name string `json:"name"`
	Size int64  `json:"size"`
	Sha  string `json:"sha"`
	Meta M      `json:"meta,omitempty"`
	file string
	data []byte
}

func key() []byte      { b, _ := base64.RawURLEncoding.DecodeString(st.Phone.Key); return b }
func gcm() cipher.AEAD { return gcmOf(key()) }
func gcmOf(k []byte) cipher.AEAD {
	b, _ := aes.NewCipher(k)
	g, _ := cipher.NewGCM(b)
	return g
}
func box(plain []byte, about string) []byte {
	n := make([]byte, 12)
	rand.Read(n)
	return gcm().Seal(n, n, plain, []byte(about))
}
func unbox(b []byte, about string) ([]byte, error) {
	if len(b) < 28 {
		return nil, say("قصير")
	}
	return gcm().Open(nil, b[:12], b[12:], []byte(about))
}

func home() []string { // where the phone finds this computer
	o := []string{}
	a, _ := net.InterfaceAddrs()
	for _, x := range a {
		if n, ok := x.(*net.IPNet); ok {
			if ip := n.IP.To4(); ip != nil && ip.IsPrivate() {
				if strings.HasPrefix(ip.String(), "192.168.") {
					o = append([]string{ip.String()}, o...)
				} else {
					o = append(o, ip.String())
				}
			}
		}
	}
	return o
}

func phoneView() M {
	p := st.Phone
	link := "hers://pair?h=" + strings.Join(home(), ",") + "&p=" + strconv.Itoa(phonePort) + "&k=" + p.Key
	news := []string{}
	if b := brain(st.Send); b != nil && p.Brain != b.Num {
		news = append(news, fmt.Sprintf("عقل %d", b.Num))
	}
	n := 0
	for _, x := range st.Pics {
		if x.State == "yes" {
			n++
		}
	}
	return M{"link": link, "home": home(), "seen": p.Seen, "app": p.App, "brain": p.Brain, "got": p.Got, "release": st.Release, "held": p.Held, "refused": p.Refused, "backup": p.Backup, "left": p.Left, "news": news, "pics": n, "parts": st.Parts}
}

var shas = map[string]string{}

func shaOf(p string) string {
	i, err := os.Stat(p)
	if err != nil {
		return ""
	}
	k := fmt.Sprint(p, i.Size(), i.ModTime().UnixNano())
	if s := shas[k]; s != "" {
		return s
	}
	f, err := os.Open(p)
	if err != nil {
		return ""
	}
	defer f.Close()
	h := sha256.New()
	io.Copy(h, f)
	shas[k] = hex.EncodeToString(h.Sum(nil))
	return shas[k]
}

// Made when he presses «حدّث»: everything together, one state.
func pack() ([]item, error) {
	o := []item{}
	add := func(kind, id, name, file string, data []byte, meta M) {
		x := item{ID: id, Kind: kind, Name: name, Meta: meta, file: file, data: data}
		if file != "" {
			i, err := os.Stat(file)
			if err != nil {
				return
			}
			x.Size, x.Sha = i.Size(), shaOf(file)
		} else {
			h := sha256.Sum256(data)
			x.Size, x.Sha = int64(len(data)), hex.EncodeToString(h[:])
		}
		o = append(o, x)
	}
	j := func(v any) []byte { b, _ := json.Marshal(v); return b }
	add("profile", "profile", "", "", j(st.Profile), nil)
	add("words", "words", "", "", j(st.Words), nil)
	if b := jpegOf(facePath(), 1024); b != nil {
		add("face", "face", "", "", b, nil)
	}
	if b := brain(st.Send); b != nil {
		add("brain", fmt.Sprintf("brain-%d", b.Num), "", brainFile(b.Num), nil, M{"num": b.Num})
	}
	here, his := []M{}, []M{}
	for _, p := range st.Pics {
		if p.State == "yes" || p.State == "sent" {
			here = append(here, M{"file": "home-" + p.ID + ".jpg", "about": p.About})
			if b := jpegOf(path("الصور", p.File), 1280); b != nil {
				add("picture", p.ID, "", "", b, M{"about": p.About, "secret": p.Secret})
			}
		}
	}
	for _, p := range st.Mine {
		if b := jpegOf(path("صوري", p.File), 1000); b != nil {
			his = append(his, M{"file": "mine-" + p.ID + ".jpg", "about": p.About})
			add("mine", p.ID, "", "", b, nil)
		}
	}
	add("album", "album", "", "", j(M{"album": here, "mine": his}), nil) // what he took away here goes away there too, unless she already sent it
	for _, t := range tools {
		for _, k := range st.Parts {
			if k == t.Key && toolReady(k) {
				add("part", "part-"+k, t.Phone, toolPath(t), nil, M{"key": k})
			}
		}
	}
	o = append(o, monthItems()...) // only while it is open with his password
	return o, nil
}

var packed []item

func servePhone() {
	mux := http.NewServeMux()
	open := func(f func(w http.ResponseWriter, r *http.Request, about string)) http.HandlerFunc {
		return func(w http.ResponseWriter, r *http.Request) {
			t, sig, _ := strings.Cut(r.Header.Get("X-Home"), ".")
			about := r.Method + " " + r.URL.RequestURI()
			h := hmac.New(sha256.New, key())
			h.Write([]byte(t + " " + about))
			s, _ := hex.DecodeString(sig)
			at, _ := strconv.ParseInt(t, 10, 64)
			if !hmac.Equal(s, h.Sum(nil)) || time.Since(time.Unix(at, 0)).Abs() > 26*time.Hour {
				http.Error(w, "", 404) // to a stranger there is nothing here
				return
			}
			mu.Lock()
			st.Phone.Seen = time.Now().Unix()
			mu.Unlock()
			f(w, r, about)
		}
	}
	mux.HandleFunc("GET /m", open(func(w http.ResponseWriter, r *http.Request, about string) {
		mu.Lock()
		defer mu.Unlock()
		if packed == nil && st.Release > 0 {
			packed, _ = pack()
		}
		b, _ := json.Marshal(M{"release": st.Release, "items": packed})
		w.Write(box(b, about))
	}))
	mux.HandleFunc("GET /f", open(func(w http.ResponseWriter, r *http.Request, about string) {
		q := r.URL.Query()
		off, _ := strconv.ParseInt(q.Get("o"), 10, 64)
		n, _ := strconv.ParseInt(q.Get("n"), 10, 64)
		mu.Lock()
		var x *item
		for i := range packed {
			if packed[i].ID == q.Get("id") {
				x = &packed[i]
			}
		}
		if id, ok := strings.CutPrefix(q.Get("id"), "wish-"); ok {
			if b := wishFile(id); b != nil {
				x = &item{Size: int64(len(b)), data: b}
			}
		}
		mu.Unlock()
		if x == nil || off < 0 || n < 1 || n > 16<<20 || off >= x.Size {
			http.Error(w, "", 404)
			return
		}
		n = min(n, x.Size-off)
		b := make([]byte, n)
		if x.file == "" {
			copy(b, x.data[off:])
		} else {
			f, err := os.Open(x.file)
			if err != nil {
				http.Error(w, "", 404)
				return
			}
			defer f.Close()
			if _, err := io.ReadFull(io.NewSectionReader(f, off, n), b); err != nil {
				http.Error(w, "", 500)
				return
			}
		}
		w.Write(box(b, about))
	}))
	mux.HandleFunc("POST /say", open(func(w http.ResponseWriter, r *http.Request, about string) {
		b, _ := io.ReadAll(io.LimitReader(r.Body, 4<<20))
		t, err := unbox(b, about)
		if err != nil {
			http.Error(w, "", 404)
			return
		}
		var x struct {
			App     string                         `json:"app"`
			Brain   int                            `json:"brain"`
			Got     int64                          `json:"got"`
			Held    []any                          `json:"held"`
			Left    int                            `json:"left"`
			Refused string                         `json:"refused"`
			Wishes  []struct{ ID, Text string }    `json:"wishes"`
			Seen    []struct{ File, About string } `json:"seen"`
			Took    []string                       `json:"took"`
			Given   []string                       `json:"given"`
			Months  map[string]string              `json:"months"`
			Back    []string                       `json:"back"`
		}
		json.Unmarshal(t, &x)
		mu.Lock()
		defer mu.Unlock()
		p := &st.Phone
		p.App, p.Brain, p.Held, p.Left, p.Refused = x.App, x.Brain, x.Held, x.Left, x.Refused
		if x.Got > 0 && x.Got == st.Release && p.Got != x.Got {
			for _, y := range st.Pics {
				if y.State == "yes" && y.At < st.Release {
					y.State = "sent"
				}
			}
		}
		p.Got = x.Got
		list := []Wish{}
		for _, y := range x.Wishes {
			list = append(list, Wish{ID: y.ID, Text: y.Text})
		}
		for _, y := range x.Seen { // her eyes on the phone, for pictures that went without a word
			id := strings.TrimSuffix(y.File[strings.Index(y.File, "-")+1:], ".jpg")
			for _, p := range append(append([]*Pic{}, st.Pics...), st.Mine...) {
				if p.ID == id && p.About == "" && p.By == "" {
					p.About, p.By, p.Saw = y.About, "eye", y.About
				}
			}
		}
		monthsTaken(x.Months)
		for _, m := range x.Back { // he brought its talk back on the phone: the month begins again
			if v := st.Months.List[m]; v != nil && v.State == "done" {
				os.Remove(monthFile(m))
				delete(st.Months.List, m)
			}
		}
		back := wishesFrom(list, x.Took, x.Given)
		back["months"] = monthsHave()
		o, _ := json.Marshal(back)
		save()
		w.Write(box(o, about))
	}))
	mux.HandleFunc("POST /month", open(func(w http.ResponseWriter, r *http.Request, about string) {
		b, _ := io.ReadAll(io.LimitReader(r.Body, 40<<20))
		t, err := unbox(b, about)
		if err == nil {
			err = phoneMonth(r.URL.Query().Get("m"), t)
		}
		if err != nil {
			http.Error(w, "", 404)
			return
		}
		w.Write(box([]byte("{}"), about))
	}))
	mux.HandleFunc("POST /backup", open(func(w http.ResponseWriter, r *http.Request, about string) {
		b, _ := io.ReadAll(io.LimitReader(r.Body, 20<<20))
		t, err := unbox(b, about)
		if err != nil {
			http.Error(w, "", 404)
			return
		}
		q := r.URL.Query()
		off, _ := strconv.ParseInt(q.Get("o"), 10, 64)
		p := path("نسخ احتياطية", "من التلفون.part")
		f, err := os.OpenFile(p, os.O_CREATE|os.O_WRONLY, 0o644)
		if err == nil {
			if off == 0 {
				f.Truncate(0)
			}
			_, err = f.WriteAt(t, off)
			f.Close()
		}
		if err == nil && q.Get("last") == "1" {
			err = os.Rename(p, path("نسخ احتياطية", who.Name+" "+time.Now().Format("2006-01-02 15-04")+".backup"))
			keepFew()
			mu.Lock()
			st.Phone.Backup = time.Now().Unix()
			save()
			mu.Unlock()
		}
		if err != nil {
			log.Println("backup", err)
			http.Error(w, "", 500)
			return
		}
		w.Write(box([]byte("{}"), about))
	}))
	for {
		err := http.ListenAndServe(":"+strconv.Itoa(phonePort), mux)
		log.Println("phone", err)
		time.Sleep(10 * time.Second)
	}
}

func keepFew() { // the last ten
	l, _ := filepath.Glob(path("نسخ احتياطية", "*.backup"))
	for i := 0; i < len(l)-10; i++ {
		os.Remove(l[i])
	}
}

func init() {
	acts["release"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if l, ok := q["parts"].([]any); ok {
			st.Parts = nil
			for _, x := range l {
				if s, ok := x.(string); ok {
					st.Parts = append(st.Parts, s)
				}
			}
		}
		p, err := pack()
		if err != nil {
			return nil, err
		}
		st.Release, packed = time.Now().Unix(), p
		save()
		return M{"release": st.Release, "count": len(p)}, nil
	}
	acts["new_key"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		k := make([]byte, 32)
		rand.Read(k)
		st.Phone = Phone{Key: base64.RawURLEncoding.EncodeToString(k)}
		save()
		return phoneView(), nil
	}
}
