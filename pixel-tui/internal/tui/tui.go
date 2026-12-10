package tui

import (
	"os"
	"os/signal"
	"regexp"
	"strconv"
	"strings"
	"syscall"
	"unsafe"
)

const (
	Cyan   = "\x1b[36m"
	BCyan  = "\x1b[1;36m"
	Yellow = "\x1b[1;33m"
	Green  = "\x1b[1;32m"
	Red    = "\x1b[1;31m"
	Dim    = "\x1b[2m"
	Reset  = "\x1b[0m"
)

var ansiRe = regexp.MustCompile(`\x1b\[[0-9;]*m`)

type winsize struct {
	Row    uint16
	Col    uint16
	Xpixel uint16
	Ypixel uint16
}

// TermSize returns terminal (cols, lines), falling back to env COLUMNS/LINES or defaults.
func TermSize(defCols, defLines int) (int, int) {
	var ws winsize
	_, _, errno := syscall.Syscall(
		syscall.SYS_IOCTL,
		os.Stdout.Fd(),
		uintptr(syscall.TIOCGWINSZ),
		uintptr(unsafe.Pointer(&ws)),
	)
	if errno == 0 && ws.Col > 0 && ws.Row > 0 {
		return int(ws.Col), int(ws.Row)
	}
	c, l := defCols, defLines
	if v, err := strconv.Atoi(os.Getenv("COLUMNS")); err == nil && v > 0 {
		c = v
	}
	if v, err := strconv.Atoi(os.Getenv("LINES")); err == nil && v > 0 {
		l = v
	}
	return c, l
}

// IsTTY reports whether stdin and stdout are terminals.
func IsTTY() bool {
	var t syscall.Termios
	_, _, e1 := syscall.Syscall(syscall.SYS_IOCTL, os.Stdin.Fd(), uintptr(syscall.TCGETS), uintptr(unsafe.Pointer(&t)))
	_, _, e2 := syscall.Syscall(syscall.SYS_IOCTL, os.Stdout.Fd(), uintptr(syscall.TCGETS), uintptr(unsafe.Pointer(&t)))
	return e1 == 0 && e2 == 0
}

// EnableCBreak puts stdin in non-canonical, no-echo mode and returns a restore func.
func EnableCBreak() (func(), error) {
	fd := os.Stdin.Fd()
	var old syscall.Termios
	if _, _, errno := syscall.Syscall(syscall.SYS_IOCTL, fd, uintptr(syscall.TCGETS), uintptr(unsafe.Pointer(&old))); errno != 0 {
		return func() {}, errno
	}
	raw := old
	raw.Lflag &^= syscall.ECHO | syscall.ICANON
	raw.Cc[syscall.VMIN] = 1
	raw.Cc[syscall.VTIME] = 0
	if _, _, errno := syscall.Syscall(syscall.SYS_IOCTL, fd, uintptr(syscall.TCSETS), uintptr(unsafe.Pointer(&raw))); errno != 0 {
		return func() {}, errno
	}
	return func() {
		syscall.Syscall(syscall.SYS_IOCTL, fd, uintptr(syscall.TCSETS), uintptr(unsafe.Pointer(&old)))
	}, nil
}

// EnterAltScreen switches to alternate screen and hides the cursor.
func EnterAltScreen() {
	os.Stdout.WriteString("\x1b[?1049h\x1b[?25l")
}

// LeaveAltScreen restores the cursor and main screen.
func LeaveAltScreen() {
	os.Stdout.WriteString("\x1b[?25h\x1b[?1049l")
}

// StartInputLoops starts stdin byte reader and SIGWINCH/SIGINT/SIGTERM channels.
func StartInputLoops() (keys <-chan byte, winch <-chan os.Signal, quit <-chan os.Signal) {
	kCh := make(chan byte, 16)
	go func() {
		buf := make([]byte, 1)
		for {
			n, err := os.Stdin.Read(buf)
			if err != nil || n == 0 {
				close(kCh)
				return
			}
			kCh <- buf[0]
		}
	}()

	wCh := make(chan os.Signal, 4)
	signal.Notify(wCh, syscall.SIGWINCH)

	qCh := make(chan os.Signal, 2)
	signal.Notify(qCh, syscall.SIGINT, syscall.SIGTERM)

	return kCh, wCh, qCh
}

// VisibleLen counts runes excluding ANSI SGR sequences.
func VisibleLen(s string) int {
	clean := ansiRe.ReplaceAllString(s, "")
	return len([]rune(clean))
}

// FitANSI truncates s to width visible runes (preserving ANSI codes) and pads with spaces.
func FitANSI(s string, width int) string {
	if width <= 0 {
		return ""
	}
	vlen := VisibleLen(s)
	if vlen <= width {
		return s + strings.Repeat(" ", width-vlen)
	}

	var b strings.Builder
	vis := 0
	target := width - 1
	for i := 0; i < len(s) && vis < target; {
		if loc := ansiRe.FindStringIndex(s[i:]); loc != nil && loc[0] == 0 {
			b.WriteString(s[i : i+loc[1]])
			i += loc[1]
			continue
		}
		r := []rune(s[i:])[0]
		b.WriteRune(r)
		vis++
		i += len(string(r))
	}
	b.WriteString(Reset + "…")
	res := b.String()
	pad := width - VisibleLen(res)
	if pad > 0 {
		res += strings.Repeat(" ", pad)
	}
	return res
}

// BoxLine wraps content inside cyan vertical borders fitted to innerW.
func BoxLine(content string, innerW int) string {
	return BCyan + "│" + Reset + FitANSI(content, innerW) + BCyan + "│" + Reset
}

// CenterText centers plain text within width runes.
func CenterText(s string, width int) string {
	runes := []rune(s)
	if len(runes) >= width {
		return string(runes[:width])
	}
	left := (width - len(runes)) / 2
	right := width - len(runes) - left
	return strings.Repeat(" ", left) + s + strings.Repeat(" ", right)
}
