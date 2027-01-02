package main

import (
	"net/http"
	"net/http/httptest"
	"testing"
)

// The ways the sites write their news files.
func TestFeeds(t *testing.T) {
	rss := `<?xml version="1.0" encoding="UTF-8"?><rss version="2.0" xmlns:atom="http://www.w3.org/2005/Atom" xmlns:media="http://search.yahoo.com/mrss/"><channel><title>موقع</title><atom:link href="a" rel="self"/><item><media:title></media:title><title><![CDATA[خبر أول]]></title><link>https://a/1</link></item><item><title>خبر ثاني &nbsp; x & y</title><link>https://a/2</link></item></channel></rss>`
	atom := `<feed xmlns="http://www.w3.org/2005/Atom"><title>م</title><entry><title>خبر أول</title><link href="https://a/1"/></entry><entry><title>ثاني</title></entry></feed>`
	for i, b := range []string{rss, "\ufeff" + rss, "\n\n " + rss, atom} {
		if o := titles([]byte(b)); len(o) != 2 || o[0] != "خبر أول" {
			t.Errorf("%d: %q", i, o)
		}
	}
	if o := titles([]byte("<!doctype html><html><head><title>x</title></head><body><p>مرحبا</body></html>")); len(o) != 0 {
		t.Errorf("a page is not a news file: %q", o)
	}
}

// The whole way: he pastes the address of the file, or only the site's.
func TestFindFeed(t *testing.T) {
	s := httptest.NewTLSServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		switch r.URL.Path {
		case "/rss":
			w.Write([]byte(`<?xml version="1.0"?><rss><channel><item><title>خبر</title></item></channel></rss>`))
		case "/":
			w.Write([]byte(`<html><body>أهلا</body></html>`))
		default:
			w.WriteHeader(404)
		}
	}))
	defer s.Close()
	old := http.DefaultTransport
	http.DefaultTransport = s.Client().Transport
	defer func() { http.DefaultTransport = old }()
	for _, u := range []string{s.URL + "/rss", s.URL} {
		if x, l, err := findFeed(u); err != nil || x != s.URL+"/rss" || len(l) != 1 {
			t.Errorf("%s: %s %q %v", u, x, l, err)
		}
	}
}
