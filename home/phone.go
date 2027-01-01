package main

import (
	"context"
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
	"sync"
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
	Again   int64  `json:"again"`   // he asked for the brain to go once more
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
	return M{"link": link, "home": home(), "seen": p.Seen, "app": p.App, "brain": p.Brain, "got": p.Got, "release": st.Release, "again": p.Again, "held": p.Held, "refused": p.Refused, "backup": p.Backup, "left": p.Left, "news": news, "pics": n, "parts": st.Parts}
}

// What a big file is, counted once and kept on the disk. Counting 3.5 GB takes minutes on a flash drive, so it never happens while anything waits for it.
var (
	shaMu   sync.Mutex
	shas    map[string]string
	counted struct{ now, all int64 }
)

func shaKey(p string) string {
	i, err := os.Stat(p)
	if err != nil {
		return ""
	}
	return fmt.Sprint(filepath.Base(p), "|", i.Size(), "|", i.ModTime().Unix())
}
func shaOf(ctx context.Context, p string) string {
	k := shaKey(p)
	shaMu.Lock()
	defer shaMu.Unlock()
	if shas == nil {
		shas = map[string]string{}
		b, _ := os.ReadFile(path("ملفات البرنامج", "sums.json"))
		json.Unmarshal(b, &shas)
	}
	if s := shas[k]; s != "" || k == "" {
		return s
	}
	f, err := os.Open(p)
	if err != nil {
		return ""
	}
	defer f.Close()
	h, b := sha256.New(), make([]byte, 4<<20)
	for {
		if ctx.Err() != nil {
			return ""
		}
		n, err := f.Read(b)
		h.Write(b[:n])
		mu.Lock()
		counted.now += int64(n)
		mu.Unlock()
		if err != nil {
			break
		}
	}
	shas[k] = hex.EncodeToString(h.Sum(nil))
	o, _ := json.Marshal(shas)
	writeSafe(path("ملفات البرنامج", "sums.json"), o)
	return shas[k]
}

// A picture as the phone gets it, made once.
func jpegKept(p string, most int) []byte {
	k := shaKey(p)
	if k == "" {
		return nil
	}
	h := sha256.Sum256([]byte(fmt.Sprint(k, "|", most)))
	f := path("ملفات البرنامج", "صور جاهزة", hex.EncodeToString(h[:12])+".jpg")
	if b, err := os.ReadFile(f); err == nil && len(b) > 0 {
		return b
	}
	b := jpegOf(p, most)
	if b != nil {
		writeSafe(f, b)
	}
	return b
}

// Made when he presses «حدّث»: everything together, one state.
// It looks at everything under the lock, for a moment, and does the slow part outside it.
func pack(ctx context.Context) []item {
	o := []item{}
	mu.Lock()
	type todo struct {
		kind, id, file, about string
		most                  int
		meta                  M
	}
	slow := []todo{}
	add := func(kind, id, name, file string, data []byte, meta M) {
		x := item{ID: id, Kind: kind, Name: name, Meta: meta, file: file, data: data}
		if file != "" {
			i, err := os.Stat(file)
			if err != nil {
				return
			}
			x.Size, x.Sha = i.Size(), shaOf(ctx, file)
		} else {
			h := sha256.Sum256(data)
			x.Size, x.Sha = int64(len(data)), hex.EncodeToString(h[:])
		}
		o = append(o, x)
	}
	j := func(v any) []byte { b, _ := json.Marshal(v); return b }
	add("nerve", "nerve", "", "", j(nerveForPhone()), nil)
	add("profile", "profile", "", "", j(st.Profile), nil)
	add("words", "words", "", "", j(st.Words), nil)
	slow = append(slow, todo{kind: "face", id: "face", file: facePath(), most: 1024})
	here, his := []M{}, []M{}
	for _, p := range st.Pics {
		if p.State == "yes" || p.State == "sent" {
			slow = append(slow, todo{kind: "picture", id: p.ID, file: path("الصور", p.File), most: 1280, meta: M{"about": p.About, "secret": p.Secret}})
			here = append(here, M{"file": "home-" + p.ID + ".jpg", "about": p.About})
		}
	}
	for _, p := range st.Mine {
		slow = append(slow, todo{kind: "mine", id: p.ID, file: path("صوري", p.File), most: 1000})
		his = append(his, M{"file": "mine-" + p.ID + ".jpg", "about": p.About})
	}
	add("album", "album", "", "", j(M{"album": here, "mine": his}), nil) // what he took away here goes away there too, unless she already sent it
	big := []todo{}
	if b := brain(st.Send); b != nil {
		big = append(big, todo{kind: "brain", id: fmt.Sprintf("brain-%d", b.Num), file: brainFile(b.Num), meta: M{"num": b.Num}})
	}
	for _, t := range tools {
		for _, k := range st.Parts {
			if k == t.Key && toolReady(k) {
				big = append(big, todo{kind: "part", id: "part-" + k, about: t.Phone, file: toolPath(t), meta: M{"key": k}})
			}
		}
	}
	o = append(o, monthItems()...) // only while it is open with his password
	counted.now, counted.all = 0, 0
	for _, x := range big {
		if i, err := os.Stat(x.file); err == nil {
			counted.all += i.Size()
		}
	}
	mu.Unlock()
	for _, x := range slow {
		if ctx.Err() != nil {
			return nil
		}
		if b := jpegKept(x.file, x.most); b != nil {
			add(x.kind, x.id, "", "", b, x.meta)
		}
	}
	for _, x := range big {
		if add(x.kind, x.id, x.about, x.file, nil, x.meta); ctx.Err() != nil {
			return nil
		}
	}
	return o
}

var packing context.CancelFunc

// Starts getting ready in the background. Everything else goes on meanwhile.
func prepare() {
	if packing != nil {
		packing()
	}
	ctx, stop := context.WithCancel(context.Background())
	packing, packed = stop, nil
	go func() {
		defer func() {
			if e := recover(); e != nil {
				log.Println("pack", e)
			}
		}()
		p := pack(ctx)
		mu.Lock()
		if ctx.Err() == nil {
			packed, packing = p, nil
		}
		mu.Unlock()
	}()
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
		if packed == nil && packing == nil && st.Release > 0 {
			prepare()
		}
		busy := 0
		if packing != nil {
			busy = 1
		}
		b, _ := json.Marshal(M{"release": st.Release, "items": packed, "preparing": busy})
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
			App     string                                    `json:"app"`
			Brain   int                                       `json:"brain"`
			Got     int64                                     `json:"got"`
			Held    []any                                     `json:"held"`
			Left    int                                       `json:"left"`
			Refused string                                    `json:"refused"`
			Wishes  []struct{ ID, Text, By, Said, At string } `json:"wishes"`
			Seen    []struct{ File, About string }            `json:"seen"`
			Took    []string                                  `json:"took"`
			Given   []string                                  `json:"given"`
			Months  map[string]string                         `json:"months"`
			Back    []string                                  `json:"back"`
			His     M                                         `json:"his"`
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
			at, _ := strconv.ParseInt(y.At, 10, 64)
			list = append(list, Wish{ID: y.ID, Text: y.Text, By: y.By, Said: y.Said, At: at})
		}
		for _, y := range x.Seen { // her eyes on the phone, for pictures that went without a word
			id := strings.TrimSuffix(y.File[strings.Index(y.File, "-")+1:], ".jpg")
			for _, p := range append(append([]*Pic{}, st.Pics...), st.Mine...) {
				if p.ID == id && p.About == "" && p.By == "" {
					p.About, p.By, p.Saw = y.About, "eye", y.About
				}
			}
		}
		if x.His != nil { // what he wrote about himself on the phone
			nerveFromPhone(x.His)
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
		st.Release = time.Now().Unix()
		save()
		prepare()
		return M{"release": st.Release}, nil
	}
	acts["preparing"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if yes(q, "stop") && packing != nil {
			packing()
			packing, st.Release = nil, 0
			save()
		}
		part := 0.0
		if counted.all > 0 {
			part = min(1, float64(counted.now)/float64(counted.all))
		}
		return M{"on": packing != nil, "part": part, "count": len(packed), "stopped": st.Release == 0}, nil
	}
	acts["resend"] = func(q M, r *http.Request) (any, error) { // a brain the phone refused goes again
		mu.Lock()
		defer mu.Unlock()
		st.Phone.Refused, st.Phone.Again = "", time.Now().Unix()
		st.Release = time.Now().Unix()
		save()
		prepare()
		return nil, nil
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
