package main

import (
	"crypto/ecdh"
	"crypto/hkdf"
	"crypto/pbkdf2"
	"crypto/rand"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"net/http"
	"os"
	"sort"
	"strings"
	"time"
)

// A month of their talk, read over on his computer: what matters stays in words, and what does not may leave. He decides on every line; nothing leaves by itself.
// Everything of it lies locked. The phone's part can come in while it is locked, but only his password opens it to be read.

type MonthMark struct { // the little that is known without the password
	State string `json:"state"` // new, reading, ready, sent, done
	N     int    `json:"n"`
	Part  int    `json:"part"`
	Of    int    `json:"of"`
	Sha   string `json:"sha"`
}
type Months struct {
	Salt []byte                `json:"salt"`
	Pub  []byte                `json:"pub"`
	Priv []byte                `json:"priv"` // locked with his password
	List map[string]*MonthMark `json:"list"`
}
type Line struct {
	ID   int64  `json:"id"`
	Mine int    `json:"mine"`
	At   int64  `json:"at"`
	Text string `json:"text"`
}
type Point struct {
	Who  string  `json:"who"`  // he, she, both
	Kind string  `json:"kind"` // date, person, promise, quarrel, fact, happy, other
	Text string  `json:"text"`
	At   int64   `json:"at"`
	IDs  []int64 `json:"ids"` // the very messages it came from
	By   string  `json:"by"`  // "" the reader, "me" his own words
}
type Month struct {
	Lines  []Line  `json:"lines"`
	Off    int64   `json:"off"`
	Points []Point `json:"points"`
	Done   int     `json:"done"` // pieces already read
	Drop   []int64 `json:"drop"`
}

var opened *ecdh.PrivateKey
var monthErr string
var reading string // the month being read now

func monthFile(m string) string { return path("ملفات البرنامج", "أشهر", m+".locked") }
func okMonth(m string) bool     { _, err := time.Parse("2006-01", m); return err == nil }

func passKey(pass string, salt []byte) []byte {
	k, _ := pbkdf2.Key(sha256.New, pass, salt, 600_000, 32)
	return k
}
func lockWith(k, b []byte) []byte {
	n := make([]byte, 12)
	rand.Read(n)
	return gcmOf(k).Seal(n, n, b, nil)
}
func openWith(k, b []byte) ([]byte, error) {
	if len(b) < 28 {
		return nil, say("قصير")
	}
	return gcmOf(k).Open(nil, b[:12], b[12:], nil)
}
func shared(p *ecdh.PrivateKey, q *ecdh.PublicKey, first []byte) ([]byte, error) {
	s, err := p.ECDH(q)
	if err != nil {
		return nil, err
	}
	return hkdf.Key(sha256.New, s, first, "month", 32)
}

func putMonth(name string, m *Month) error { // needs no password
	pub, err := ecdh.X25519().NewPublicKey(st.Months.Pub)
	if err != nil {
		return err
	}
	e, _ := ecdh.X25519().GenerateKey(rand.Reader)
	k, err := shared(e, pub, e.PublicKey().Bytes())
	if err != nil {
		return err
	}
	b, _ := json.Marshal(m)
	return writeSafe(monthFile(name), append(e.PublicKey().Bytes(), lockWith(k, b)...))
}
func getMonth(name string) (*Month, error) {
	if opened == nil {
		return nil, say("اكتب كلمة السر أول.")
	}
	b, err := os.ReadFile(monthFile(name))
	if err != nil || len(b) < 60 {
		return nil, say("ما لقيت حكي هالشهر. بيرجع يوصل من التلفون.")
	}
	e, err := ecdh.X25519().NewPublicKey(b[:32])
	if err != nil {
		return nil, err
	}
	k, err := shared(opened, e, b[:32])
	if err != nil {
		return nil, err
	}
	if b, err = openWith(k, b[32:]); err != nil {
		return nil, say("ملف هالشهر خربان.")
	}
	m := &Month{}
	return m, json.Unmarshal(b, m)
}

func monthsView() M {
	l, wait := []M{}, 0
	for k, v := range st.Months.List {
		l = append(l, M{"month": k, "state": v.State, "n": v.N, "part": v.Part, "of": v.Of})
		if v.State != "done" && v.State != "sent" {
			wait++
		}
	}
	sort.Slice(l, func(i, j int) bool { return l[i]["month"].(string) > l[j]["month"].(string) })
	return M{"set": len(st.Months.Pub) > 0, "open": opened != nil, "list": l, "wait": wait, "error": monthErr, "reader": toolReady("read") && program("llama-server") != "", "reading": reading}
}

// The phone is told which months are here already, and only sends when he has chosen a password.
func monthsHave() M {
	if len(st.Months.Pub) == 0 {
		return M{"on": false}
	}
	h := []string{}
	for k := range st.Months.List {
		h = append(h, k)
	}
	return M{"on": true, "have": h}
}

func monthItem(name string, m *Month) item {
	type kept struct {
		Who  string `json:"who"`
		Text string `json:"text"`
		At   int64  `json:"at"`
	}
	o := struct {
		Month string  `json:"month"`
		Items []kept  `json:"items"`
		Drop  []int64 `json:"drop"`
	}{name, []kept{}, m.Drop}
	for _, p := range m.Points {
		if strings.TrimSpace(p.Text) != "" {
			o.Items = append(o.Items, kept{p.Who, p.Text, p.At})
		}
	}
	if o.Drop == nil {
		o.Drop = []int64{}
	}
	b, _ := json.Marshal(o)
	h := sha256.Sum256(b)
	return item{ID: "month-" + name, Kind: "month", Name: name, data: b, Size: int64(len(b)), Sha: hex.EncodeToString(h[:])}
}

// What he decided waits for the phone in memory only, never on the disk in the open.
func monthItems() []item {
	o := []item{}
	if opened == nil {
		return o
	}
	for k, v := range st.Months.List {
		if v.State == "sent" {
			if m, err := getMonth(k); err == nil {
				o = append(o, monthItem(k, m))
			}
		}
	}
	return o
}
func offerMonths() {
	l := []item{}
	for _, x := range packed {
		if x.Kind != "month" {
			l = append(l, x)
		}
	}
	packed = append(l, monthItems()...)
}

func monthsTaken(x map[string]string) { // the phone did as he decided: the talk itself leaves this computer
	for k, sha := range x {
		v := st.Months.List[k]
		if v == nil || v.State != "sent" || v.Sha != sha {
			continue
		}
		if m, err := getMonth(k); err == nil {
			m.Lines, m.Drop = nil, nil
			for i := range m.Points {
				m.Points[i].IDs = nil
			}
			if putMonth(k, m) == nil {
				v.State = "done"
			}
		}
	}
	if opened != nil {
		offerMonths()
	}
}

const pieceLines = 50

func pieces(n int) int { return (n + pieceLines - 1) / pieceLines }

const monthSystem = `You read a piece of a private chat between a man (هو) and his girlfriend (هي), in Palestinian colloquial Arabic. Pick out only what is worth remembering a year from now. Reply only with the JSON.
Worth it: dates and plans, people and what they did, promises, quarrels and making up, facts about him or about her, likes and dislikes, news from work or family, health, a big moment between them.
Not worth it: greetings, small talk, what they are doing right now, food of the day, jokes, flirting. Most pieces have between zero and four things. An empty list is a good answer.
For each thing:
"who": "he" if it is about him or he said it about himself, "she" if it is about her or she said it about herself, "both" if it happened between them.
"kind": date, person, promise, quarrel, fact, happy or other.
"text": one short sentence in simple Palestinian Arabic, starting with "هو" or "هي" or "هم", with the names, numbers and days exactly as written. Say only what is written. Never guess, never add.
"lines": the numbers of the lines it came from, one to four of them.`

func (m *Month) piece(i int) (string, []Line) {
	l := m.Lines[i*pieceLines : min(len(m.Lines), (i+1)*pieceLines)]
	o, day := "", ""
	for n, x := range l {
		if d := time.Unix(x.At+m.Off, 0).UTC().Format("2006-01-02"); d != day {
			day = d
			o += "[" + d + "]\n"
		}
		w := "هي"
		if x.Mine == 1 {
			w = "هو"
		}
		t := []rune(strings.Join(strings.Fields(x.Text), " "))
		if len(t) > 400 {
			t = append(t[:400], '…')
		}
		o += fmt.Sprintf("%d %s: %s\n", n+1, w, string(t))
	}
	return o, l
}

func near(a, b string) bool {
	x, y := map[string]bool{}, 0
	for _, w := range strings.Fields(plain(a)) {
		x[w] = true
	}
	f := strings.Fields(plain(b))
	for _, w := range f {
		if x[w] {
			y++
		}
	}
	return len(f) > 0 && len(x) > 0 && float64(y) >= 0.75*float64(max(len(x), len(f)))
}

func readPiece(text string, l []Line) ([]Point, error) {
	var o struct {
		Choices []struct{ Message struct{ Content string } }
	}
	one := M{"type": "object", "properties": M{"who": M{"type": "string", "enum": []string{"he", "she", "both"}}, "kind": M{"type": "string", "enum": []string{"date", "person", "promise", "quarrel", "fact", "happy", "other"}}, "text": M{"type": "string", "maxLength": 240}, "lines": M{"type": "array", "items": M{"type": "integer", "minimum": 1, "maximum": len(l)}, "minItems": 1, "maxItems": 4}}, "required": []string{"who", "kind", "text", "lines"}, "additionalProperties": false}
	body := M{"messages": []M{{"role": "system", "content": monthSystem}, {"role": "user", "content": text}}, "temperature": 0.1, "max_tokens": 900, "chat_template_kwargs": M{"enable_thinking": false},
		"response_format": M{"type": "json_schema", "json_schema": M{"name": "month", "schema": M{"type": "object", "properties": M{"things": M{"type": "array", "items": one, "maxItems": 6}}, "required": []string{"things"}, "additionalProperties": false}}}}
	if err := quietPost(mouthAt+"/v1/chat/completions", body, &o); err != nil || len(o.Choices) == 0 {
		return nil, say("القارئ ما جاوب")
	}
	var x struct {
		Things []struct {
			Who, Kind, Text string
			Lines           []int
		}
	}
	if json.Unmarshal([]byte(o.Choices[0].Message.Content), &x) != nil {
		return nil, nil // cut in the middle: this piece gives nothing, and its talk is still there to be read
	}
	r := []Point{}
	for _, t := range x.Things {
		p := Point{Who: t.Who, Kind: t.Kind, Text: strings.TrimSpace(t.Text)}
		seen := map[int]bool{}
		for _, n := range t.Lines {
			if n >= 1 && n <= len(l) && !seen[n] {
				seen[n] = true
				p.IDs = append(p.IDs, l[n-1].ID)
				if p.At == 0 || l[n-1].At < p.At {
					p.At = l[n-1].At
				}
			}
		}
		if p.Text != "" && len(p.IDs) > 0 {
			r = append(r, p)
		}
	}
	return r, nil
}

func readMonth(name string) {
	tries := 0
	defer func() { mu.Lock(); reading = ""; mu.Unlock() }()
	for {
		mu.Lock()
		v := st.Months.List[name]
		if v == nil || v.State != "reading" || opened == nil {
			mu.Unlock()
			return
		}
		m, err := getMonth(name)
		if err != nil {
			monthErr, v.State = err.Error(), "new"
			mu.Unlock()
			return
		}
		if m.Done >= pieces(len(m.Lines)) {
			v.State, v.Part = "ready", v.Of
			save()
			mu.Unlock()
			return
		}
		i := m.Done
		text, l := m.piece(i)
		mu.Unlock()
		if painting() { // one heavy thing at a time
			time.Sleep(4 * time.Second)
			continue
		}
		eyeStop.Store(true)
		mouth.Lock()
		lastTalk = time.Now()
		err = mouth.ready(reader, false)
		var got []Point
		if err == nil {
			got, err = readPiece(text, l)
		}
		lastTalk = time.Now()
		mouth.Unlock()
		mu.Lock()
		if v = st.Months.List[name]; v == nil || v.State != "reading" || opened == nil {
			mu.Unlock()
			return
		}
		if err != nil {
			if tries++; tries > 2 {
				monthErr, v.State = "وقف التلخيص: "+err.Error()+". اكبس «لخّص» وبيكمّل من مكانه.", "new"
				save()
				mu.Unlock()
				return
			}
			mu.Unlock()
			time.Sleep(3 * time.Second)
			continue
		}
		tries = 0
		if m, err = getMonth(name); err == nil && m.Done == i {
			for _, p := range got {
				again := false
				for _, q := range m.Points {
					again = again || near(q.Text, p.Text)
				}
				if !again {
					m.Points = append(m.Points, p)
				}
			}
			m.Done++
			v.Part, v.Of = m.Done, pieces(len(m.Lines))
			putMonth(name, m)
			save()
		}
		mu.Unlock()
	}
}

func init() {
	phoneMonth = func(name string, b []byte) error {
		x := struct {
			Messages []Line `json:"messages"`
			Off      int64  `json:"off"`
		}{}
		if !okMonth(name) || json.Unmarshal(b, &x) != nil || len(x.Messages) == 0 {
			return say("month")
		}
		mu.Lock()
		defer mu.Unlock()
		if len(st.Months.Pub) == 0 || st.Months.List[name] != nil {
			return nil
		}
		if err := putMonth(name, &Month{Lines: x.Messages, Off: x.Off}); err != nil {
			return err
		}
		if st.Months.List == nil {
			st.Months.List = map[string]*MonthMark{}
		}
		st.Months.List[name] = &MonthMark{State: "new", N: len(x.Messages), Of: pieces(len(x.Messages))}
		save()
		return nil
	}
	acts["month_open"] = func(q M, r *http.Request) (any, error) { // the first time it is chosen, afterwards it is asked for
		pass := str(q, "pass")
		mu.Lock()
		defer mu.Unlock()
		if len(st.Months.Pub) == 0 {
			if len([]rune(pass)) < 6 {
				return nil, say("لازم 6 خانات أو أكثر.")
			}
			salt := make([]byte, 16)
			rand.Read(salt)
			p, err := ecdh.X25519().GenerateKey(rand.Reader)
			if err != nil {
				return nil, err
			}
			st.Months = Months{Salt: salt, Pub: p.PublicKey().Bytes(), Priv: lockWith(passKey(pass, salt), p.Bytes()), List: map[string]*MonthMark{}}
			opened = p
			save()
			return monthsView(), nil
		}
		b, err := openWith(passKey(pass, st.Months.Salt), st.Months.Priv)
		if err != nil {
			time.Sleep(time.Second)
			return nil, say("كلمة السر مش صحيحة.")
		}
		if opened, err = ecdh.X25519().NewPrivateKey(b); err != nil {
			return nil, err
		}
		for _, v := range st.Months.List { // it was closed in the middle of reading
			if v.State == "reading" && reading == "" {
				v.State = "new"
			}
		}
		if packed == nil && st.Release > 0 {
			packed, _ = pack()
		}
		offerMonths()
		return monthsView(), nil
	}
	acts["month_close"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		opened = nil
		offerMonths()
		return monthsView(), nil
	}
	acts["month_forget"] = func(q M, r *http.Request) (any, error) { // forgotten password: only this computer's copies go, the phone keeps its talk and sends again
		mu.Lock()
		defer mu.Unlock()
		for k := range st.Months.List {
			os.Remove(monthFile(k))
		}
		st.Months, opened, monthErr = Months{}, nil, ""
		offerMonths()
		save()
		return monthsView(), nil
	}
	acts["month_read"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		name := str(q, "month")
		v := st.Months.List[name]
		if v == nil || opened == nil {
			return nil, say("افتحه بكلمة السر أول.")
		}
		if yes(q, "stop") {
			if v.State == "reading" {
				v.State = "new"
			}
			save()
			return monthsView(), nil
		}
		if reading != "" {
			return nil, say("في شهر ثاني عم بيتلخّص. استنى يخلص.")
		}
		if !toolReady("read") || program("llama-server") == "" {
			return nil, say("بده «قارئ المشاهد والبرومبت». نزّله من «التلفون والملفات». وبتقدر تراجع الشهر وتكتب المهم بإيدك بدونه.")
		}
		if v.State == "new" {
			v.State, monthErr, reading = "reading", "", name
			save()
			go readMonth(name)
		}
		return monthsView(), nil
	}
	acts["month"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		name := str(q, "month")
		m, err := getMonth(name)
		if err != nil {
			return nil, err
		}
		return M{"month": name, "lines": m.Lines, "off": m.Off, "points": m.Points, "drop": m.Drop, "mark": st.Months.List[name]}, nil
	}
	keep := func(q M) (string, *Month, error) {
		name := str(q, "month")
		v := st.Months.List[name]
		m, err := getMonth(name)
		if err != nil {
			return "", nil, err
		}
		if v == nil || v.State == "reading" {
			return "", nil, say("استنى يخلص التلخيص، أو وقّفه.")
		}
		b, _ := json.Marshal(q["points"])
		p := []Point{}
		if json.Unmarshal(b, &p) != nil {
			return "", nil, say("ما انحفظ.")
		}
		here := map[int64]bool{}
		for _, l := range m.Lines {
			here[l.ID] = true
		}
		first := int64(0)
		if t, e := time.Parse("2006-01", name); e == nil {
			first = t.AddDate(0, 0, 14).Unix()
		}
		m.Points = []Point{}
		for _, x := range p {
			if x.Text = strings.TrimSpace(x.Text); x.Text == "" {
				continue
			}
			if x.Who != "he" && x.Who != "she" {
				x.Who = "both"
			}
			if x.At <= 0 {
				x.At = first
			}
			m.Points = append(m.Points, x)
		}
		m.Drop = nil
		b, _ = json.Marshal(q["drop"])
		d := []int64{}
		json.Unmarshal(b, &d)
		for _, x := range d {
			if here[x] {
				m.Drop = append(m.Drop, x)
			}
		}
		return name, m, putMonth(name, m)
	}
	acts["month_save"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		name, _, err := keep(q)
		if err == nil {
			if v := st.Months.List[name]; v.State == "sent" { // changed before the phone took it: it waits for his word again
				v.State = "ready"
				offerMonths()
				save()
			}
		}
		return M{}, err
	}
	acts["month_send"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		name, m, err := keep(q)
		if err != nil {
			return nil, err
		}
		v := st.Months.List[name]
		v.State, v.Sha = "sent", monthItem(name, m).Sha
		if packed == nil && st.Release > 0 {
			packed, _ = pack()
		}
		offerMonths()
		save()
		return M{"kept": len(m.Points), "drop": len(m.Drop)}, nil
	}
}

var phoneMonth func(name string, b []byte) error
