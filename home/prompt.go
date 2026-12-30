package main

import (
	"encoding/json"
	"fmt"
	"net/http"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

// He writes what he wants in his own words, with pictures or without. The painter's own reader puts it in order, and only the parts he spoke of change:
// her face, her age, her clothes on and her hands stand outside of what can be written. Her brain has no part in any of it.

type Ref struct {
	ID   string `json:"id"`   // ref:file, pic:id, or a thing of her world
	Role string `json:"role"` // wear, place, pose, colors, thing
}
type Got struct {
	Key string `json:"key"`
	En  string `json:"en"`
	Ar  string `json:"ar"`
}
type Prompt struct {
	ID      string `json:"id"`
	Text    string `json:"text"`
	Subject string `json:"subject"` // her, place, wear
	Section string `json:"section"`
	Refs    []Ref  `json:"refs"`
	Got     []Got  `json:"got"`
	Full    string `json:"full"`
	Short   string `json:"short"`
	About   string `json:"about"`
	At      int64  `json:"at"`
}

func asked(id string) *Prompt {
	for _, a := range st.Prompts {
		if id != "" && a.ID == id {
			return a
		}
	}
	return nil
}
func refFile(id string) string {
	if f, ok := strings.CutPrefix(id, "ref:"); ok {
		return path("ملفات البرنامج", "مرفقات", filepath.Base(f))
	}
	if f, ok := strings.CutPrefix(id, "pic:"); ok {
		if p := pic(f); p != nil {
			return path("الصور", p.File)
		}
		return ""
	}
	if t := thing(id); t != nil {
		return path("عالمها", t.File)
	}
	return ""
}
func (a *Prompt) files() []string {
	o := []string{}
	if a.Subject == "her" {
		o = append(o, facePath())
	}
	for _, r := range a.Refs {
		if f := refFile(r.ID); f != "" {
			if _, err := os.Stat(f); err == nil {
				o = append(o, f)
			}
		}
	}
	return o
}

// How she looks in words lies in her own private file, never in the code.

var keysHer = []string{"place", "clothes", "doing", "mood", "light", "view", "extra"}
var keysThing = []string{"what", "details", "light", "extra"}

func (a *Prompt) keys() []string {
	if a.Subject == "her" {
		return keysHer
	}
	return keysThing
}

func (a *Prompt) system() string {
	s := "You turn a wish written in Palestinian colloquial Arabic into the parts of a prompt for an image generator. Reply only with the JSON.\n" +
		"For every key give \"en\": a short, concrete English phrase, and \"ar\": the same in simple Palestinian Arabic, two to six words.\n" +
		"Use only what he wrote. What he did not mention stays an empty string in both. Never add people, objects, colors or moods of your own.\n" +
		"Keep every color and every small detail he wrote. Never describe her face, age, hair color or body: they are fixed elsewhere. A hairstyle he asks for goes to \"extra\".\n"
	if a.Subject == "her" {
		s += "Keys: place = where she is. clothes = what she wears, with colors. doing = pose or action, what she holds. mood = her expression. light = time of day, weather, light. view = selfie, close, full body, from the side, mirror. extra = anything else.\n"
	} else {
		s += "It is a picture of a place or of clothes only, with nobody in it. Keys: what = the thing itself. details = colors, materials, furniture, pattern. light = time of day, light. extra = anything else.\n"
	}
	s += "Words he may use: كنزة sweater, بلوزة blouse, تنورة skirt, بنطلون trousers, كندرة shoes, بوط boots, لفحة scarf, شال shawl, جاكيت jacket, بيجاما pyjamas, هودي hoodie, طقم outfit, تخت bed, كنباية sofa, برداية curtain, سجادة rug, خزانة wardrobe, مراية mirror, شباك window, بلكونة balcony, سطح rooftop, حارة neighborhood street, كاسة شاي glass of tea, فنجان قهوة small coffee cup, ختيار old man, شتا rain, غيم clouds, المغرب sunset, العصر late afternoon, الصبح morning, عتمة dark, ضو light, بتضحك laughing, مبسوطة happy, زعلانة sad, سرحانة lost in thought, نعسانة sleepy, مستحية shy, قاعدة sitting, واقفة standing, متكية leaning, ماسكة holding, شعرها مربوط hair tied up, شعرها مفتوح hair down, من قريب close-up, من بعيد from a distance, زهري pink, كحلي navy blue, موف purple, سكني grey, بيج beige."
	return s
}

func (a *Prompt) roles() string {
	n, o := 0, ""
	if a.Subject == "her" {
		n = 1
	}
	for _, r := range a.Refs {
		n++
		x := map[string]string{"wear": "the clothes", "place": "the place", "pose": "the pose", "colors": "the colors and mood", "thing": "the thing itself"}[r.Role]
		about := ""
		if p := pic(strings.TrimPrefix(r.ID, "pic:")); p != nil {
			about = p.About
		} else if t := thing(r.ID); t != nil {
			about = t.Name
		}
		o += fmt.Sprintf("\nصورة %d attached for %s", n, x)
		if about != "" {
			o += ": " + about
		}
	}
	if o != "" {
		o = "\n\nHe also attached pictures. Leave the key that a picture already answers empty, unless he wrote a change to it." + o
	}
	return o
}

func (a *Prompt) understand() error {
	props, need := M{}, []string{}
	for _, k := range a.keys() {
		props[k] = M{"type": "object", "properties": M{"en": M{"type": "string", "maxLength": 220}, "ar": M{"type": "string", "maxLength": 160}}, "required": []string{"en", "ar"}, "additionalProperties": false}
		need = append(need, k)
	}
	var o struct {
		Choices []struct{ Message struct{ Content string } }
	}
	body := M{"messages": []M{{"role": "system", "content": a.system()}, {"role": "user", "content": a.Text + a.roles()}}, "temperature": 0.1, "max_tokens": 700, "chat_template_kwargs": M{"enable_thinking": false},
		"response_format": M{"type": "json_schema", "json_schema": M{"name": "scene", "schema": M{"type": "object", "properties": props, "required": need, "additionalProperties": false}}}}
	if err := quietPost(mouthAt+"/v1/chat/completions", body, &o); err != nil || len(o.Choices) == 0 {
		return say("ما قدر يقرأ الطلب. جرّب كمان مرة.")
	}
	x := map[string]Got{}
	if json.Unmarshal([]byte(o.Choices[0].Message.Content), &x) != nil {
		return say("ما فهم الطلب. اكتبه بجملة أوضح.")
	}
	a.Got = nil
	for _, k := range a.keys() {
		g := x[k]
		g.Key, g.En, g.Ar = k, tidyPart(g.En), tidyPart(g.Ar)
		if g.En != "" {
			a.Got = append(a.Got, g)
		}
	}
	return nil
}
func tidyPart(s string) string {
	s = strings.Trim(strings.Join(strings.Fields(s), " "), " .,،")
	if x := strings.ToLower(s); x == "none" || x == "n/a" || x == "null" || x == "unspecified" || x == "not specified" || x == "empty" {
		return ""
	}
	return s
}
func (a *Prompt) got(k string) string {
	for _, g := range a.Got {
		if g.Key == k {
			return g.En
		}
	}
	return ""
}

func (a *Prompt) compose() {
	at := map[string]int{}
	n := 0
	if a.Subject == "her" {
		n = 1
	}
	for _, r := range a.Refs {
		n++
		if at[r.Role] == 0 {
			at[r.Role] = n
		}
	}
	long, short, ar := []string{}, []string{}, []string{}
	put := func(l, s string) {
		if l != "" {
			long = append(long, l)
		}
		if s != "" {
			short = append(short, s)
		}
	}
	mix := func(role, key, seen, change, plain string) { // the picture says it, his words change it
		v := a.got(key)
		switch {
		case at[role] > 0 && v != "":
			put(fmt.Sprintf(seen, at[role])+change+v, plain+v)
		case at[role] > 0:
			put(fmt.Sprintf(seen, at[role]), "")
		case v != "":
			put(plain+v, plain+v)
		}
	}
	if a.Subject == "her" {
		mix("place", "place", "in exactly the place shown in image %d", ", but ", "")
		mix("pose", "doing", "in the same pose as in image %d", ", ", "")
		if at["wear"] == 0 && a.got("clothes") == "" {
			put("wearing a simple modest everyday outfit", "simple modest everyday outfit")
		} else {
			mix("wear", "clothes", "wearing exactly the clothes shown in image %d", ", but ", "wearing ")
		}
		for _, k := range []string{"mood", "view"} {
			put(a.got(k), a.got(k))
		}
		mix("colors", "light", "with the colors and mood of image %d", ", ", "")
		put(a.got("extra"), a.got("extra"))
		a.Full = "Candid everyday smartphone photo of one adult woman, 24 years old. She is the same woman as in image 1, with exactly the same face, eyes, nose, lips and hair. She is " + strings.Join(long, ", ") + ". Fully dressed, natural and unposed, realistic skin, natural hands with five fingers each, no text, no watermark."
		a.Short = "candid smartphone photo, " + who.Look + ", " + strings.Join(short, ", ") + ", fully dressed, natural hands, realistic, no text"
	} else {
		mix("thing", "what", "exactly what is shown in image %d", ", but ", "")
		mix("place", "details", "in the style of image %d", ", ", "")
		if at["wear"] > 0 {
			put(fmt.Sprintf("the clothes shown in image %d", at["wear"]), "")
		}
		mix("colors", "light", "with the colors and mood of image %d", ", ", "")
		put(a.got("extra"), a.got("extra"))
		end := ", nobody in the picture, realistic photo, the whole thing in the frame, no text, no watermark."
		if a.Subject == "wear" {
			end = ", laid out neatly on a plain light background" + end
		}
		a.Full = "Photo of " + strings.Join(long, ", ") + end
		a.Short = "photo, " + strings.Join(short, ", ") + strings.TrimSuffix(end, ".")
	}
	if t := strings.TrimSpace(st.Tail); t != "" {
		a.Full, a.Short = a.Full+" "+t, a.Short+", "+t
	}
	for _, g := range a.Got {
		if g.Ar != "" {
			ar = append(ar, g.Ar)
		}
	}
	a.About = strings.Join(ar, "، ")
	if a.About == "" {
		a.About = a.Text
	}
}

func init() {
	acts["prompt"] = func(q M, r *http.Request) (any, error) {
		b, _ := json.Marshal(q)
		var a Prompt
		json.Unmarshal(b, &a)
		a.Text = strings.TrimSpace(a.Text)
		if a.Subject == "" {
			a.Subject = "her"
		}
		if a.Text == "" && len(a.Refs) == 0 {
			return nil, say("اكتب شو بدك، أو أرفق صورة.")
		}
		bad := say("الرسم بيكون بلبسها دايمًا، وكبيرة. غيّر هالكلمة.")
		if notAllowed(a.Text) {
			return nil, bad
		}
		if !toolReady("read") {
			return nil, say("بده «قارئ المشاهد» أول، مرة وحدة (2.5 جيجا). نزّله من «التلفون والملفات».")
		}
		if painting() {
			return nil, say("الرسام شغّال، والجهاز ما بيكفي للثنين. استناه أو وقّفه.")
		}
		if a.Text != "" {
			eyeStop.Store(true)
			mouth.Lock()
			lastTalk = time.Now()
			err := mouth.ready(reader, false)
			if err == nil {
				err = a.understand()
			}
			lastTalk = time.Now()
			mouth.Unlock()
			if err != nil {
				return nil, err
			}
		}
		for _, g := range a.Got {
			if notAllowed(g.En) || notAllowed(g.Ar) {
				return nil, bad
			}
		}
		mu.Lock()
		defer mu.Unlock()
		a.compose()
		a.At = time.Now().Unix()
		if old := asked(a.ID); old != nil {
			*old = a
		} else {
			a.ID = strconv.FormatInt(time.Now().UnixNano(), 36)
			st.Prompts = append(st.Prompts, &a)
		}
		save()
		return a, nil
	}
	acts["prompt_do"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if v, ok := q["tail"].(string); ok {
			if notAllowed(v) {
				return nil, say("غيّر هالكلمة.")
			}
			st.Tail = strings.TrimSpace(v)
			save()
			return nil, nil
		}
		a := asked(str(q, "id"))
		if a == nil {
			return nil, say("ما لقيته.")
		}
		switch {
		case yes(q, "drop"):
			for i, x := range st.Prompts {
				if x == a {
					st.Prompts = append(st.Prompts[:i], st.Prompts[i+1:]...)
					break
				}
			}
		case yes(q, "paint"):
			if !painterReady() {
				return nil, say("الرسام بده ملفاته أول، مرة وحدة (5.4 جيجا). نزّلها من «التلفون والملفات».")
			}
			c, n := *a, max(num(q, "count"), 1)
			if c.Subject != "her" && c.Section == "" {
				c.Section = map[string]string{"wear": "خزانتها", "place": "بيتها"}[c.Subject]
			}
			go func() {
				brushMu.Lock()
				delete(paintSt, "error")
				for i := 0; i < n; i++ {
					queue = append(queue, order{ask: &c})
				}
				brushMu.Unlock()
			}()
		default: // changed by hand
			for _, k := range []string{"full", "short"} {
				if v, ok := q[k].(string); ok {
					if notAllowed(v) {
						return nil, say("الرسم بيكون بلبسها دايمًا، وكبيرة. غيّر هالكلمة.")
					}
					if k == "full" {
						a.Full = v
					} else {
						a.Short = v
					}
				}
			}
		}
		save()
		return nil, nil
	}
}
