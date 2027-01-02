package main

import (
	"bytes"
	"compress/gzip"
	"context"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"time"
)

type Brain struct {
	Num   int    `json:"num"`
	At    int64  `json:"at"`
	Size  int64  `json:"size"`
	Books int    `json:"books"`
	Talks int    `json:"talks"`
	Lines int    `json:"lines"`
	Note  string `json:"note"`
	Sha   string `json:"sha"`
}

func brainFile(n int) string  { return path("العقول", fmt.Sprintf("brain-%d.gguf", n)) }
func reportFile(n int) string { return path("العقول", fmt.Sprintf("تقرير %d.txt", n)) }
func dataFile(n int) string   { return path("العقول", fmt.Sprintf("محادثات %d.txt", n)) }
func brain(n int) *Brain {
	for _, b := range st.Brains {
		if b.Num == n {
			return b
		}
	}
	return nil
}
func nextBrain() int {
	n := 1
	for _, b := range st.Brains {
		if b.Num >= n {
			n = b.Num + 1
		}
	}
	return n
}

type Kaggle struct {
	User string `json:"user"`
	Key  string `json:"key"` // locked with the Windows account, useless anywhere else
}
type Job struct {
	State string  `json:"state"` // "", sending, waiting, running, fetching, failed, done
	Num   int     `json:"num"`
	Slug  string  `json:"slug"`
	Say   string  `json:"say"`
	Began int64   `json:"began"`
	Part  float64 `json:"part"`
	About M       `json:"about"`
	Tries int     `json:"tries"`
}

// The whole training as one notebook: his books, the steps, and the exact tool versions.
func notebook(num int, data string) []byte {
	var z bytes.Buffer
	g := gzip.NewWriter(&z)
	g.Write([]byte(data))
	g.Close()
	exam := []any{}
	for _, l := range strings.Split(st.Exam, "\n") {
		if l = strings.TrimSpace(l); l != "" {
			exam = append(exam, l)
		}
	}
	cfg, _ := json.Marshal(M{"name": who.Name, "number": num, "exam": exam})
	file := func(n string) string { b, _ := inside.ReadFile("train/" + n); return string(b) }
	b64 := func(s string) string { return base64.StdEncoding.EncodeToString([]byte(s)) }
	cell := func(kind, s string) M {
		c := M{"cell_type": kind, "metadata": M{}, "source": s}
		if kind == "code" {
			c["outputs"] = []any{}
			c["execution_count"] = nil
		}
		return c
	}
	put := fmt.Sprintf("import base64, gzip, os\nos.makedirs('/tmp/w', exist_ok=True)\nput = lambda n, b: open('/tmp/w/' + n, 'wb').write(b)\nput('data.txt', gzip.decompress(base64.b64decode('%s')))\nput('config.json', base64.b64decode('%s'))\nput('train.py', base64.b64decode('%s'))\nput('finish.sh', base64.b64decode('%s'))\nprint(open('/tmp/w/data.txt', encoding='utf-8').read()[:600])",
		base64.StdEncoding.EncodeToString(z.Bytes()), base64.StdEncoding.EncodeToString(cfg), b64(file("train.py")), b64(file("finish.sh")))
	nb := M{"nbformat": 4, "nbformat_minor": 5, "metadata": M{"kernelspec": M{"name": "python3", "display_name": "Python 3", "language": "python"}, "language_info": M{"name": "python"}, "accelerator": "GPU"},
		"cells": []any{
			cell("markdown", "# تدريب، عقل رقم "+fmt.Sprint(num)+"\nمن **Settings** اختار: Accelerator = **GPU T4 x2**، وInternet = **On**. بعدها **Save Version ← Save & Run All**.\nلما يخلص، من **Output** نزّل `brain.gguf` و`report.txt`."),
			cell("code", "import torch\nassert torch.cuda.is_available(), 'ما في كرت شاشة: من Settings اختار GPU T4 x2'\nprint(torch.__version__, torch.cuda.get_device_name(0))"),
			cell("code", "!pip install -q "+strings.TrimSpace(file("versions.txt"))),
			cell("code", put),
			cell("code", "from huggingface_hub import snapshot_download\nsnapshot_download('unsloth/gemma-4-E2B', local_dir='/tmp/raw', allow_patterns=['*.json', '*.safetensors', '*.jinja', 'tokenizer*'])\nprint('الخام جاهز')"),
			cell("code", "!cd /tmp/w && python train.py --data data.txt --config config.json --model /tmp/raw --out /tmp/merged --report /kaggle/working/report.txt --minutes 480 && rm -rf /tmp/raw\nassert os.path.exists('/kaggle/working/report.txt') and os.path.isdir('/tmp/merged'), 'التدريب ما كمل'"),
			cell("code", "!bash /tmp/w/finish.sh /tmp/merged "+fmt.Sprint(num)+" /kaggle/working/brain.gguf /tmp/f\nassert os.path.getsize('/kaggle/working/brain.gguf') > 1e9\nprint('خلص')"),
		}}
	b, _ := json.Marshal(nb)
	return b
}

func kaggle(name string, body any, out any) error {
	b, _ := json.Marshal(body)
	base := "https://api.kaggle.com/v1/kernels.KernelsApiService/"
	if v := os.Getenv("HOME_KAGGLE"); v != "" {
		base = v
	}
	req, _ := http.NewRequest("POST", base+name, bytes.NewReader(b))
	req.Header.Set("Content-Type", "application/json")
	req.Header.Set("User-Agent", "kaggle-api/v1.7.0")
	key := unlock(st.Kaggle.Key)
	if strings.HasPrefix(key, "KGAT") {
		req.Header.Set("Authorization", "Bearer "+key)
	} else {
		req.SetBasicAuth(st.Kaggle.User, key)
	}
	r, err := (&http.Client{Timeout: 3 * time.Minute}).Do(req)
	if err != nil {
		return say("ما وصلت لـKaggle. تأكد من الإنترنت.")
	}
	defer r.Body.Close()
	t, _ := io.ReadAll(io.LimitReader(r.Body, 32<<20))
	if r.StatusCode == 401 || r.StatusCode == 403 {
		return say("Kaggle ما قبل المفتاح، أو الحساب مش مأكد برقم تلفون. شوف «إذا علقت».")
	}
	if r.StatusCode >= 400 {
		var e struct {
			Message string `json:"message"`
		}
		json.Unmarshal(t, &e)
		return say("Kaggle رفض (" + fmt.Sprint(r.StatusCode) + "): " + e.Message)
	}
	var e struct {
		Error string `json:"error"`
	}
	json.Unmarshal(t, &e)
	if e.Error != "" {
		return say("Kaggle حكى: " + e.Error)
	}
	if out != nil {
		return json.Unmarshal(t, out)
	}
	return nil
}

func setJob(f func(j *Job)) { mu.Lock(); f(&st.Job); save(); mu.Unlock() }

// Looks every minute how far it is; survives closing the program, because the training runs there and not here.
func followJob() {
	for ; ; time.Sleep(wait()) {
		mu.Lock()
		j := st.Job
		mu.Unlock()
		switch j.State {
		case "waiting", "running":
			var s struct {
				Status  string `json:"status"`
				Failure string `json:"failureMessage"`
			}
			if err := kaggle("GetKernelSessionStatus", M{"userName": st.Kaggle.User, "kernelSlug": j.Slug}, &s); err != nil {
				log.Println("status", err)
				continue
			}
			switch strings.ToUpper(s.Status) {
			case "RUNNING":
				setJob(func(j *Job) {
					j.State, j.Say = "running", "بتتدرّب هسا على Kaggle. بتقدر تسكّر البرنامج."
				})
			case "COMPLETE":
				setJob(func(j *Job) { j.State, j.Say, j.Part = "fetching", "خلصت. عم بنزّل عقلها…", 0 })
			case "ERROR", "CANCEL_ACKNOWLEDGED", "CANCEL_REQUESTED":
				setJob(func(j *Job) {
					j.State, j.Say = "failed", "التدريب وقف على Kaggle. "+s.Failure+" افتح صفحته من الزر وشوف آخر سطر."
				})
			default:
				setJob(func(j *Job) { j.State, j.Say = "waiting", "بالدور على Kaggle." })
			}
		case "fetching":
			if err := fetchBrain(j); err != nil {
				log.Println("fetch", err)
				setJob(func(j *Job) {
					j.Tries++
					j.Say = "التنزيل انقطع، وبيكمّل من مكانه لحاله. " + err.Error()
					if j.Tries > 30 {
						j.State = "failed"
						j.Say = "التنزيل ما زبط. نزّل brain.gguf من صفحة Kaggle وادخله من «عقل من ملف»."
					}
				})
			}
		}
	}
}
func wait() time.Duration {
	if os.Getenv("HOME_KAGGLE") != "" {
		return 300 * time.Millisecond
	}
	return 45 * time.Second
}

func fetchBrain(j Job) error {
	var o struct {
		Files []struct{ URL, FileName string } `json:"files"`
	}
	if err := kaggle("ListKernelSessionOutput", M{"userName": st.Kaggle.User, "kernelSlug": j.Slug, "pageSize": 50}, &o); err != nil {
		return err
	}
	got := false
	for _, f := range o.Files {
		switch f.FileName {
		case "report.txt":
			fetch(context.Background(), f.URL, reportFile(j.Num), 0, nil)
		case "brain.gguf":
			if err := fetch(context.Background(), f.URL, brainFile(j.Num), 0, func(p float64) { mu.Lock(); st.Job.Part = p; mu.Unlock() }); err != nil {
				return err
			}
			got = true
		}
	}
	if !got {
		return say("الملف لسا مش ظاهر بـKaggle.")
	}
	mu.Lock()
	defer mu.Unlock()
	if err := addBrain(j.Num, j.About); err != nil {
		st.Job.State, st.Job.Say = "failed", err.Error()
		save()
		return nil
	}
	st.Job.State, st.Job.Say = "done", fmt.Sprintf("عقل %d صار عندك. احكي معها، وإذا عجبتك ابعتيها عالتلفون.", j.Num)
	st.Job.Say = strings.ReplaceAll(st.Job.Say, "ابعتيها", "ابعتها")
	save()
	return nil
}

func addBrain(num int, about M) error {
	f, err := os.Open(brainFile(num))
	if err != nil {
		return say("ملف العقل مش موجود.")
	}
	head := make([]byte, 1<<20)
	n, _ := io.ReadFull(f, head)
	i, _ := f.Stat()
	f.Close()
	if n < 4 || string(head[:4]) != "GGUF" {
		os.Rename(brainFile(num), brainFile(num)+".bad")
		return say("الملف مش عقل، أو نزل ناقص.")
	}
	if !bytes.Contains(head[:n], []byte("hers.brain")) {
		os.Rename(brainFile(num), brainFile(num)+".bad")
		return say("هاد ملف عقل عادي، مش من تدريبك.")
	}
	get := func(k string) int {
		switch v := about[k].(type) {
		case float64:
			return int(v)
		case int:
			return v
		}
		return 0
	}
	if b := brain(num); b == nil {
		st.Brains = append(st.Brains, &Brain{Num: num, At: time.Now().Unix(), Size: i.Size(), Books: get("books"), Talks: get("talks"), Lines: get("lines")})
	}
	st.Talk = num
	keepTwo()
	return nil
}

// Goes on where it stopped.
func fetch(ctx context.Context, url, to string, size int64, tell func(float64)) error {
	part := to + ".part"
	os.MkdirAll(filepath.Dir(to), 0o755)
	f, err := os.OpenFile(part, os.O_CREATE|os.O_RDWR, 0o644)
	if err != nil {
		return say("ما في مجال أكتب الملف.")
	}
	defer f.Close()
	have, _ := f.Seek(0, io.SeekEnd)
	req, _ := http.NewRequestWithContext(ctx, "GET", url, nil)
	if have > 0 {
		req.Header.Set("Range", fmt.Sprintf("bytes=%d-", have))
	}
	r, err := http.DefaultClient.Do(req)
	if err != nil {
		return say("انقطع الاتصال.")
	}
	defer r.Body.Close()
	if r.StatusCode == 416 {
		f.Truncate(0)
		return say("ببلّش من الأول.")
	}
	if r.StatusCode == 200 && have > 0 {
		f.Truncate(0)
		f.Seek(0, 0)
		have = 0
	} else if r.StatusCode != 200 && r.StatusCode != 206 {
		return say(fmt.Sprintf("الموقع ردّ %d.", r.StatusCode))
	}
	total := have + r.ContentLength
	if r.ContentLength < 0 {
		total = size
	}
	buf := make([]byte, 1<<20)
	last := time.Now()
	for {
		n, e := r.Body.Read(buf)
		if n > 0 {
			if _, we := f.Write(buf[:n]); we != nil {
				return say("القرص تعبّى. فضّي مساحة.")
			}
			have += int64(n)
			if tell != nil && total > 0 && time.Since(last) > 300*time.Millisecond {
				tell(float64(have) / float64(total))
				last = time.Now()
			}
		}
		if e == io.EOF {
			break
		}
		if e != nil {
			return say("انقطع الاتصال.")
		}
	}
	if r.ContentLength >= 0 && have != total {
		return say("نزل ناقص.")
	}
	f.Close()
	os.Remove(to)
	return os.Rename(part, to)
}

func init() {
	acts["kaggle"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if yes(q, "forget") {
			st.Kaggle = Kaggle{}
			save()
			return nil, nil
		}
		user, key := strings.TrimSpace(str(q, "user")), strings.TrimSpace(str(q, "key"))
		if user == "" || len(key) < 20 {
			return nil, say("بدها اسم المستخدم والمفتاح مع بعض، زي ما هم بملف kaggle.json.")
		}
		old := st.Kaggle
		st.Kaggle = Kaggle{User: user, Key: lock(key)}
		if err := kaggle("ListKernels", M{"user": user, "pageSize": 1}, nil); err != nil {
			st.Kaggle = old
			return nil, err
		}
		save()
		return nil, nil
	}
	acts["train"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		t, about := trainingFile()
		if s := st.Job.State; s == "sending" || s == "waiting" || s == "running" || s == "fetching" {
			mu.Unlock()
			return nil, say("في تدريب شغّال. استنى يخلص.")
		}
		if about["talks"].(int) == 0 {
			mu.Unlock()
			return nil, say("ما في ولا كتاب جاهز. افتح كتابك واكبس «أصدر الكتاب».")
		}
		if l := codesIn(t); len(l) > 0 { // the training does not know how to fill them yet; as they are, she would say the braces
			mu.Unlock()
			return nil, say("بكتبك الصادرة في أكواد: " + strings.Join(l, "، ") + ". التدريب لسا ما بيعرف يبدّلها، وهيك رح تحكي القوس نفسه. خلي الكتاب «مش جاهز» لحد تحديث التدريب.")
		}
		if l := outside(t); len(l) > 0 && !yes(q, "sure") {
			mu.Unlock()
			return M{"look": l}, nil
		}
		num := nextBrain()
		nb := notebook(num, t)
		writeSafe(dataFile(num), []byte(t))
		if yes(q, "file") { // by hand: he puts it into Kaggle himself
			p := path("العقول", fmt.Sprintf("تدريب %d.ipynb", num))
			err := writeSafe(p, nb)
			mu.Unlock()
			openFolder(path("العقول"))
			return M{"saved": filepath.Base(p)}, err
		}
		if st.Kaggle.Key == "" {
			mu.Unlock()
			return nil, say("حط مفتاح Kaggle أول، أو استعمل «ملف التدريب» وارفعه بإيدك.")
		}
		slug := fmt.Sprintf("hers-%d-%s", num, time.Now().Format("0102150405"))
		st.Job = Job{State: "sending", Num: num, Slug: slug, Say: "ببعت الكتب لصفحتك الخاصة…", Began: time.Now().Unix(), About: about}
		save()
		user := st.Kaggle.User
		mu.Unlock()
		var o struct {
			Ref string `json:"ref"`
			URL string `json:"url"`
		}
		err := kaggle("SaveKernel", M{"slug": user + "/" + slug, "newTitle": slug, "text": string(nb), "language": "python", "kernelType": "notebook", "isPrivate": true, "enableGpu": true, "enableTpu": false, "enableInternet": true,
			"machineShape": "NvidiaTeslaT4", "datasetDataSources": []string{}, "competitionDataSources": []string{}, "kernelDataSources": []string{}, "modelDataSources": []string{}, "categoryIds": []string{}, "sessionTimeoutSeconds": 39600}, &o)
		setJob(func(j *Job) {
			if err != nil {
				j.State, j.Say = "failed", err.Error()
				return
			}
			if i := strings.LastIndex(o.Ref, "/"); i >= 0 && i+1 < len(o.Ref) {
				j.Slug = o.Ref[i+1:]
			}
			j.State, j.Say = "waiting", "وصلت. بالدور على Kaggle."
		})
		return nil, err
	}
	acts["train_page"] = func(q M, r *http.Request) (any, error) {
		openWeb("https://www.kaggle.com/code/" + st.Kaggle.User + "/" + st.Job.Slug)
		return nil, nil
	}
	acts["train_stop"] = func(q M, r *http.Request) (any, error) { // here only; there he stops it on its page
		setJob(func(j *Job) { *j = Job{} })
		return nil, nil
	}
	acts["train_clean"] = func(q M, r *http.Request) (any, error) {
		if err := kaggle("DeleteKernel", M{"userName": st.Kaggle.User, "kernelSlug": st.Job.Slug}, nil); err != nil {
			return nil, err
		}
		setJob(func(j *Job) { *j = Job{} })
		return nil, nil
	}
	acts["report"] = func(q M, r *http.Request) (any, error) {
		b, err := os.ReadFile(reportFile(num(q, "num")))
		if err != nil {
			return M{"text": "ما في تقرير لهالعقل."}, nil
		}
		return M{"text": string(b)}, nil
	}
	acts["brain"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		b := brain(num(q, "num"))
		if b == nil {
			return nil, say("ما لقيت هالعقل.")
		}
		if v, ok := q["note"].(string); ok {
			b.Note = v
		}
		if yes(q, "talk") {
			st.Talk = b.Num
		}
		if yes(q, "send") {
			st.Send = b.Num
		}
		save()
		return nil, nil
	}
}
