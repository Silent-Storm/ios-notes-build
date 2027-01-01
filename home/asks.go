package main

import (
	"net/http"
	"strings"
	"time"
)

// The same lines the phone puts on her page, with invented people, and questions whose answers stand in them. Nothing of his own is asked.
type asking struct {
	q, known string
	yes      []string
}

var asks_ = []asking{
	{"شو اسمي", "باسل", []string{"باسل"}}, {"بتعرفي مين أنا", "باسل", []string{"باسل"}}, {"شو اسمك", "@", []string{"@"}}, {"قديش عمرك", "26 سنة", []string{"26", "ستة وعشرين"}}, {"كم عمري", "31 سنة", []string{"31", "واحد وثلاثين"}},
	{"وين ساكنة إنتي", "ساكنة بحيفا", []string{"حيفا"}}, {"وين أنا ساكن", "ساكن بالناصرة", []string{"الناصره"}}, {"شو بشتغل أنا", "بيشتغل نجار", []string{"نجار"}}, {"شو بتشتغلي", "بتشتغل بمكتبة", []string{"مكتب"}}, {"شو اسم أخوكي", "عندها أخ اسمه يزن", []string{"يزن"}},
	{"عندك حيوانات", "عندها قطة اسمها مشمش", []string{"قطه", "مشمش", "بسه"}}, {"شو بتحبي تشربي", "بتحب القهوة", []string{"قهوه"}}, {"شو بكره أنا", "بيكره البصل", []string{"بصل"}}, {"شو اليوم", "الثلاثاء", []string{"الثلاث"}}, {"بكرا شو يوم", "الأربعاء", []string{"الاربع"}},
	{"مبارح شو كان", "كان الاثنين", []string{"الاثنين"}}, {"إحنا الصبح ولا المسا", "المسا", []string{"مسا"}}, {"قديش الساعة", "سبعة المسا", []string{"سبع", "7"}}, {"إحنا بأي شهر", "16 شباط", []string{"شباط", "2"}}, {"بأي سنة إحنا", "2027", []string{"2027"}},
	{"كيف الجو عندك", "شتا 14 درجة", []string{"شتا", "بتشتي", "مطر", "14"}}, {"كيف الجو عندي", "غيوم 12 درجة", []string{"غيوم", "غيم", "مغيم", "12"}}, {"شو عندي بكرا", "بكرا الساعة عشرة عنده دكتور أسنان", []string{"دكتور", "اسنان"}}, {"من إيمتى بنعرف بعض", "مع بعض من الصيف", []string{"صيف"}},
}

func nervePage(a asking) string {
	n := who.Name
	known := strings.ReplaceAll(a.known, "@", n)
	return "# الثلاثاء المغرب.\n# هي: اسمها " + n + ". عمرها 26 سنة. ساكنة بحيفا. بتشتغل بمكتبة. عندها أخ اسمه يزن. عندها قطة اسمها مشمش. بتحب القهوة.\n# هو: اسمه باسل. عمره 31 سنة. ساكن بالناصرة. بيشتغل نجار. بيكره البصل.\n# بيناتهم: مع بعض من الصيف.\nهو: مرحبا\n" + n + ": هلا\nهو: بكرا عندي دكتور أسنان عالعشرة\n" + n + ": إن شاء الله خير\n" +
		"# هسا الثلاثاء المسا، 16 شباط 2027، الساعة سبعة. مبارح الاثنين وبكرا الأربعاء. الجو عنده بالناصرة غيوم 12 درجة، عندها بحيفا شتا 14 درجة.\n# حكالها: بكرا الساعة عشرة عنده دكتور أسنان.\n# بتعرف: «" + a.q + "» " + known + ".\nهو: " + a.q + "\n" + n + ":"
}

func init() {
	acts["nerve_asks"] = func(q M, r *http.Request) (any, error) {
		o := []M{}
		for i, a := range asks_ {
			o = append(o, M{"i": i, "ask": a.q})
		}
		return M{"asks": o}, nil
	}
	acts["nerve_ask"] = func(q M, r *http.Request) (any, error) {
		i := num(q, "i")
		if i < 0 || i >= len(asks_) {
			return nil, say("ما في هيك سؤال.")
		}
		if painting() {
			return nil, say("الرسام شغّال. استناه.")
		}
		mouth.Lock()
		defer mouth.Unlock()
		lastTalk = time.Now()
		if err := mouth.ready(num(q, "num"), false); err != nil {
			return nil, err
		}
		a := asks_[i]
		var o struct{ Content string }
		if err := quietPost(mouthAt+"/completion", M{"prompt": nervePage(a), "n_predict": 60, "temperature": 0.7, "top_k": 40, "top_p": 0.9, "seed": 7, "stop": []string{"\nهو:", "\n#", "\n\n"}}, &o); err != nil {
			return nil, say("العقل ما رد. جرّب كمان مرة.")
		}
		said, ok := strings.TrimSpace(strings.ReplaceAll(strings.ReplaceAll(o.Content, who.Name+":", ""), "\n", " / ")), false
		for _, y := range a.yes {
			ok = ok || strings.Contains(plain(said), plain(strings.ReplaceAll(y, "@", who.Name)))
		}
		return M{"ask": a.q, "said": said, "ok": ok}, nil
	}
}
