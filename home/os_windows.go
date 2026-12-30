package main

import (
	"encoding/base64"
	"os"
	"os/exec"
	"path/filepath"
	"syscall"
	"unsafe"
)

var (
	crypt   = syscall.NewLazyDLL("crypt32.dll")
	kernel  = syscall.NewLazyDLL("kernel32.dll")
	user32  = syscall.NewLazyDLL("user32.dll")
	protect = crypt.NewProc("CryptProtectData")
	open_   = crypt.NewProc("CryptUnprotectData")
	freeMem = kernel.NewProc("LocalFree")
	space   = kernel.NewProc("GetDiskFreeSpaceExW")
	msgBox  = user32.NewProc("MessageBoxW")
)

type blob struct {
	n uint32
	p *byte
}

func dpapi(f *syscall.LazyProc, b []byte) []byte {
	if len(b) == 0 {
		return nil
	}
	in, out := blob{uint32(len(b)), &b[0]}, blob{}
	ok, _, _ := f.Call(uintptr(unsafe.Pointer(&in)), 0, 0, 0, 0, 1, uintptr(unsafe.Pointer(&out)))
	if ok == 0 {
		return nil
	}
	defer freeMem.Call(uintptr(unsafe.Pointer(out.p)))
	return append([]byte{}, unsafe.Slice(out.p, out.n)...)
}
func lock(s string) string { return base64.StdEncoding.EncodeToString(dpapi(protect, []byte(s))) }
func unlock(s string) string {
	b, _ := base64.StdEncoding.DecodeString(s)
	return string(dpapi(open_, b))
}

func quiet(c *exec.Cmd) {
	c.SysProcAttr = &syscall.SysProcAttr{HideWindow: true, CreationFlags: 0x08000000 | 0x00004000}
}
func openWeb(u string) {
	c := exec.Command("rundll32", "url.dll,FileProtocolHandler", u)
	quiet(c)
	c.Start()
}
func openFolder(p string) { exec.Command("explorer", p).Start() }
func openWindow(u string) {
	for _, d := range []string{os.Getenv("ProgramFiles(x86)"), os.Getenv("ProgramFiles")} {
		p := filepath.Join(d, "Microsoft", "Edge", "Application", "msedge.exe")
		if _, err := os.Stat(p); err == nil {
			if exec.Command(p, "--app="+u, "--window-size=1240,860").Start() == nil {
				return
			}
		}
	}
	openWeb(u)
}
func fatal(s string) {
	t, _ := syscall.UTF16PtrFromString(s)
	h, _ := syscall.UTF16PtrFromString("بيت " + who.Name)
	msgBox.Call(0, uintptr(unsafe.Pointer(t)), uintptr(unsafe.Pointer(h)), 0x30|0x100000)
	os.Exit(1)
}
func freeSpace(p string) int64 {
	s, _ := syscall.UTF16PtrFromString(p)
	var free uint64
	if ok, _, _ := space.Call(uintptr(unsafe.Pointer(s)), uintptr(unsafe.Pointer(&free)), 0, 0); ok == 0 {
		return -1
	}
	return int64(free)
}
