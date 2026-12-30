//go:build !windows

package main

import (
	"fmt"
	"os"
	"os/exec"
)

func lock(s string) string     { return s }
func unlock(s string) string   { return s }
func quiet(c *exec.Cmd)        {}
func openWeb(u string)         {}
func openFolder(p string)      {}
func openWindow(u string)      { fmt.Println(u) }
func fatal(s string)           { fmt.Println(s); os.Exit(1) }
func freeSpace(p string) int64 { return -1 }
