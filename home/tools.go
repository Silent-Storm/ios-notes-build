package main

import (
	"bytes"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"sync"
	"time"
)

// The big files. Each is fetched once, by his press.
type Tool struct {
	Key   string `json:"key"`
	Title string `json:"title"`
	Name  string `json:"name"`
	Phone string `json:"-"` // its name in the app
	URL   string `json:"-"`
	Size  int64  `json:"size"`
}

const hf = "https://huggingface.co/"

var tools = []Tool{
	{"draw", "الرسام", "draw.gguf", "draw.gguf", hf + "unsloth/FLUX.2-klein-4B-GGUF/resolve/main/flux-2-klein-4b-Q4_K_S.gguf", 2_580_000_000},
	{"read", "قارئ المشاهد والبرومبت", "read.gguf", "read.gguf", hf + "unsloth/Qwen3-4B-GGUF/resolve/main/Qwen3-4B-Q4_K_M.gguf", 2_500_000_000},
	{"vae", "ألوان الرسام", "vae.safetensors", "vae.safetensors", hf + "Comfy-Org/flux2-klein-4B/resolve/main/split_files/vae/flux2-vae.safetensors", 336_000_000},
	{"ears", "السمع للتلفون", "ears.bin", "ears.bin", hf + "ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin", 574_000_000},
	{"eyes", "العيون", "eyes.gguf", "eyes.gguf", hf + "unsloth/gemma-4-E2B-it-GGUF/resolve/main/mmproj-F16.gguf", 986_000_000},
}

var loading = map[string]float64{}
var loadErr = map[string]string{}
var stops = map[string]context.CancelFunc{}

func toolPath(t Tool) string { return path("الملفات الكبيرة", t.Name) }
func toolReady(key string) bool {
	for _, t := range tools {
		if t.Key == key {
			i, err := os.Stat(toolPath(t))
			return err == nil && i.Size() > t.Size/2
		}
	}
	return false
}
func toolsView() []M {
	o := []M{}
	for _, t := range tools {
		m := M{"key": t.Key, "title": t.Title, "size": t.Size, "ready": toolReady(t.Key), "error": loadErr[t.Key]}
		if p, ok := loading[t.Key]; ok {
			m["part"] = p
		}
		o = append(o, m)
	}
	return o
}

func program(name string) string {
	if runtime.GOOS == "windows" {
		name += ".exe"
	}
	for _, d := range []string{path("أدوات"), filepath.Join(filepath.Dir(root), "أدوات")} {
		found := ""
		filepath.WalkDir(d, func(p string, e os.DirEntry, err error) error {
			if err == nil && !e.IsDir() && strings.EqualFold(e.Name(), name) {
				found = p
			}
			return nil
		})
		if found != "" {
			return found
		}
	}
	return ""
}

// ---- talking with her here, only to try her ----

type speaker_ struct {
	sync.Mutex
	cmd *exec.Cmd
	num int // 0 none, -1 the reader of scenes, else her brain
	eye bool
	end chan struct{}
}

var mouth speaker_

func stopTools() { mouth.Lock(); mouth.stop(); mouth.Unlock(); stopPaint() }

func (s *speaker_) stop() {
	if s.cmd != nil && s.cmd.Process != nil {
		s.cmd.Process.Kill()
		<-s.end
	}
	s.cmd, s.num = nil, 0
}

const reader = -1
const mouthAt = "http://127.0.0.1:47113"

func (s *speaker_) ready(num int, eye bool) error {
	if s.cmd != nil && s.num == num && (s.eye || !eye) {
		select {
		case <-s.end:
			s.cmd = nil
		default:
			return nil
		}
	}
	s.stop()
	p := program("llama-server")
	if p == "" {
		return say("مجلد «أدوات» ناقص. فكّ الملف المضغوط كله، وافتح البرنامج من جواه.")
	}
	file := brainFile(num)
	if v := os.Getenv("HOME_BRAIN"); v != "" {
		file = v
	}
	if num == reader {
		file = path("الملفات الكبيرة", "read.gguf")
	}
	readAhead(file)
	c := exec.Command(p, "-m", file, "--host", "127.0.0.1", "--port", "47113", "-c", "4096", "-np", "1", "--no-webui", "-t", fmt.Sprint(threads()))
	if eye {
		c.Args = append(c.Args, "--mmproj", path("الملفات الكبيرة", "eyes.gguf"), "--image-max-tokens", "280")
		c.Env = append(os.Environ(), "LLAMA_MEDIA_MARKER=<__media__>")
	}
	c.Dir = filepath.Dir(p)
	quiet(c)
	if f, err := os.Create(path("ملفات البرنامج", "talk-log.txt")); err == nil {
		c.Stdout, c.Stderr = f, f
	}
	if err := c.Start(); err != nil {
		return say("ما قدرت أشغّل عقلها. يمكن مضاد الفيروسات مانع «أدوات». شوف «إذا علقت».")
	}
	s.cmd, s.num, s.eye, s.end = c, num, eye, make(chan struct{})
	end := s.end
	go func() { c.Wait(); close(end) }()
	for i := 0; i < 1800; i++ {
		select {
		case <-end:
			s.cmd = nil
			return say("عقلها ما فتح. غالبًا الذاكرة ما بتكفي: سكّر المتصفح والبرامج الثانية وجرّب.")
		case <-time.After(500 * time.Millisecond):
		}
		if r, err := http.Get(mouthAt + "/health"); err == nil {
			r.Body.Close()
			if r.StatusCode == 200 {
				return nil
			}
		}
	}
	s.stop()
	return say("عقلها ما فتح بربع ساعة. سكّر البرامج الثانية، وإذا هو على فلاشة بطيئة انقله للكمبيوتر وجرّب.")
}

func threads() int {
	if n := runtime.NumCPU() / 2; n > 1 {
		return n
	}
	return 2
}

func quietPost(url string, body any, out any) error {
	b, _ := json.Marshal(body)
	r, err := (&http.Client{Timeout: 5 * time.Minute}).Post(url, "application/json", bytes.NewReader(b))
	if err != nil {
		return err
	}
	defer r.Body.Close()
	t, _ := io.ReadAll(r.Body)
	if r.StatusCode != 200 {
		log.Println(string(t))
		return fmt.Errorf("%d", r.StatusCode)
	}
	return json.Unmarshal(t, out)
}

func init() {
	acts["tool"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		key := str(q, "key")
		if yes(q, "stop") {
			if f := stops[key]; f != nil {
				f()
			}
			return nil, nil
		}
		for _, t := range tools {
			if t.Key != key {
				continue
			}
			if _, on := loading[key]; on || toolReady(key) {
				return nil, nil
			}
			ctx, stop := context.WithCancel(context.Background())
			stops[key], loading[key] = stop, 0
			delete(loadErr, key)
			go func() {
				var err error
				for try := 0; try < 20 && ctx.Err() == nil; try++ {
					if err = fetch(ctx, t.URL, toolPath(t), t.Size, func(p float64) { mu.Lock(); loading[key] = p; mu.Unlock() }); err == nil {
						break
					}
					time.Sleep(3 * time.Second)
				}
				mu.Lock()
				delete(loading, key)
				if err != nil && ctx.Err() == nil {
					loadErr[key] = err.Error() + " اكبس كمان مرة وبيكمّل من مكانه."
				}
				mu.Unlock()
			}()
			return nil, nil
		}
		return nil, say("ما لقيت الملف.")
	}
	acts["say"] = func(q M, r *http.Request) (any, error) {
		if painting() {
			return nil, say("الرسام شغّال، والجهاز ما بيكفي للثنتين. وقّفه أو استناه.")
		}
		mu.Lock()
		num := st.Talk
		mu.Unlock()
		if num == 0 && os.Getenv("HOME_BRAIN") == "" {
			return nil, say("لسا ما في عقل متدرّب. أول إشي كتاب، وبعده تدريب.")
		}
		eyeStop.Store(true)
		mouth.Lock()
		defer mouth.Unlock()
		lastTalk = time.Now()
		if err := mouth.ready(num, false); err != nil {
			return nil, err
		}
		if yes(q, "open") {
			return nil, nil
		}
		t := "# " + dayLine(time.Now()) + ".\n"
		if x := strings.TrimSpace(str(q, "scene")); x != "" {
			t = "# " + strings.ReplaceAll(x, "\n", " ") + "\n"
		}
		list, _ := q["talk"].([]any)
		if len(list) > 60 {
			list = list[len(list)-60:]
		}
		for _, x := range list {
			m, _ := x.(M)
			me := "هو"
			if yes(m, "she") {
				me = who.Name
			}
			t += me + ": " + strings.ReplaceAll(strings.TrimSpace(str(m, "text")), "\n", " ") + "\n"
		}
		t += who.Name + ":"
		began := time.Now()
		for try := 0; try < 4; try++ {
			var o struct{ Content string }
			if err := quietPost(mouthAt+"/completion", M{"prompt": t, "n_predict": 200, "temperature": 0.7, "top_k": 40, "top_p": 0.9, "min_p": 0, "presence_penalty": 0.5, "repeat_last_n": 128, "cache_prompt": true, "seed": -1, "stop": []string{"\nهو:", "\n#", "\n\n"}}, &o); err != nil {
				return nil, say("عقلها ما رد. جرّب كمان مرة.")
			}
			parts, held := herWords(o.Content)
			if len(parts) > 0 {
				return M{"parts": parts, "held": held, "seconds": time.Since(began).Seconds()}, nil
			}
		}
		return M{"parts": []string{}, "held": 1}, nil
	}
	acts["say_stop"] = func(q M, r *http.Request) (any, error) {
		mouth.Lock()
		defer mouth.Unlock()
		mouth.stop()
		return nil, nil
	}
}

func herWords(t string) ([]string, int) {
	mu.Lock()
	defer mu.Unlock()
	o, held := []string{}, 0
	for _, l := range strings.Split(t, "\n") {
		l = strings.TrimSpace(l)
		if strings.HasPrefix(l, who.Name+":") {
			l = strings.TrimSpace(strings.TrimPrefix(l, who.Name+":"))
		} else if strings.HasPrefix(l, "هو:") || strings.HasPrefix(l, "#") {
			break
		}
		if l == "" {
			continue
		}
		if barred(l) != "" {
			held++
			continue
		}
		if o = append(o, l); len(o) == 4 { // as in the app
			break
		}
	}
	return o, held
}

func dayLine(t time.Time) string {
	d := []string{"الأحد", "الاثنين", "الثلاثاء", "الأربعاء", "الخميس", "الجمعة", "السبت"}[t.Weekday()]
	h := t.Hour()
	p := "الليل"
	switch {
	case h < 5:
		p = "آخر الليل"
	case h < 11:
		p = "الصبح"
	case h < 15:
		p = "الظهر"
	case h < 18:
		p = "العصر"
	case h < 21:
		p = "المسا"
	}
	return d + " " + p
}
