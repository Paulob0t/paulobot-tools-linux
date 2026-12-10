package main

import (
	"bufio"
	"encoding/json"
	"fmt"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"syscall"
	"time"
	"unsafe"
)

const (
	fbIOPutCon2FBMap = 0x4610
	laptopScale      = 1.25
)

type con2fbmap struct {
	Console     uint32
	Framebuffer uint32
}

type mode struct {
	W     int
	H     int
	Hz    float64
	HzStr string
}

type output struct {
	Name    string
	Enabled bool
	Best    mode
	HasMode bool
}

var modeRe = regexp.MustCompile(`^\s+(\d+)x(\d+)\s+px,\s+([0-9.]+)\s+Hz`)

func main() {
	cmd := "status"
	if len(os.Args) > 1 {
		cmd = os.Args[1]
	}

	switch cmd {
	case "pre-ly":
		if err := runPreLy(); err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(1)
		}
	case "boot", "auto":
		runBoot()
	case "watch":
		runWatch()
	case "toggle":
		runToggle()
	case "status":
		runStatus()
	case "is-rec":
		outs, err := parseWlrRandr()
		if err == nil && hasExternal(outs) && !laptopEnabled(outs) {
			os.Exit(0)
		}
		os.Exit(1)
	case "reapply":
		// Compatibilidad con ~/.local/bin/lock
	default:
		fmt.Fprintf(os.Stderr, "uso: %s [pre-ly|boot|auto|watch|toggle|status|is-rec]\n", os.Args[0])
		os.Exit(2)
	}
}

func runPreLy() error {
	// El driver nvidia carga ~2s después de que arranca este servicio: esperar a que
	// existan el monitor externo y su framebuffer antes de rendirse.
	deadline := time.Now().Add(15 * time.Second)
	for {
		fb, ok := findPreLyTarget()
		if ok {
			return mapConsole(fb)
		}
		if time.Now().After(deadline) {
			return nil
		}
		time.Sleep(250 * time.Millisecond)
	}
}

func findPreLyTarget() (uint32, bool) {
	matches, _ := filepath.Glob("/sys/class/drm/card*-*/status")
	extConnected := false
	for _, p := range matches {
		base := filepath.Base(filepath.Dir(p))
		if strings.Contains(base, "-eDP-") {
			continue
		}
		b, err := os.ReadFile(p)
		if err == nil && strings.TrimSpace(string(b)) == "connected" {
			extConnected = true
			break
		}
	}
	if !extConnected {
		return 0, false
	}

	fbMatches, _ := filepath.Glob("/sys/class/graphics/fb*/name")
	targetFB := uint32(0)
	found := false
	for _, p := range fbMatches {
		b, err := os.ReadFile(p)
		if err != nil {
			continue
		}
		name := strings.TrimSpace(string(b))
		if strings.Contains(name, "i915") {
			continue
		}
		dir := filepath.Base(filepath.Dir(p)) // fb1
		idxStr := strings.TrimPrefix(dir, "fb")
		idx, err := strconv.Atoi(idxStr)
		if err == nil && idx > 0 {
			targetFB = uint32(idx)
			found = true
			break
		}
	}
	return targetFB, found
}

func mapConsole(targetFB uint32) error {
	f, err := os.OpenFile("/dev/fb0", os.O_RDWR, 0)
	if err != nil {
		return err
	}
	defer f.Close()

	m := con2fbmap{Console: 1, Framebuffer: targetFB}
	_, _, errno := syscall.Syscall(syscall.SYS_IOCTL, f.Fd(), uintptr(fbIOPutCon2FBMap), uintptr(unsafe.Pointer(&m)))
	if errno != 0 {
		return errno
	}
	return nil
}

func parseWlrRandr() ([]output, error) {
	out, err := exec.Command("wlr-randr").Output()
	if err != nil {
		return nil, err
	}
	var outs []output
	var cur *output
	for _, line := range strings.Split(string(out), "\n") {
		if line == "" {
			continue
		}
		if line[0] != ' ' && line[0] != '\t' {
			if cur != nil {
				outs = append(outs, *cur)
			}
			fields := strings.Fields(line)
			cur = &output{Name: fields[0]}
			continue
		}
		if cur == nil {
			continue
		}
		trimmed := strings.TrimSpace(line)
		if strings.HasPrefix(trimmed, "Enabled:") {
			cur.Enabled = strings.HasSuffix(trimmed, "yes")
			continue
		}
		if m := modeRe.FindStringSubmatch(line); m != nil {
			w, _ := strconv.Atoi(m[1])
			h, _ := strconv.Atoi(m[2])
			hz, _ := strconv.ParseFloat(m[3], 64)
			cand := mode{W: w, H: h, Hz: hz, HzStr: m[3]}
			if !cur.HasMode || isBetterMode(cand, cur.Best) {
				cur.Best = cand
				cur.HasMode = true
			}
		}
	}
	if cur != nil {
		outs = append(outs, *cur)
	}
	return outs, nil
}

func isBetterMode(a, b mode) bool {
	// Evitar modos < 50 Hz (ej. TVs 4K@30Hz) cuando hay un modo fluido disponible.
	aSmooth := a.Hz >= 50
	bSmooth := b.Hz >= 50
	if aSmooth != bSmooth {
		return aSmooth
	}
	areaA := a.W * a.H
	areaB := b.W * b.H
	if areaA != areaB {
		return areaA > areaB
	}
	return a.Hz > b.Hz
}

func isLaptop(name string) bool {
	return strings.HasPrefix(name, "eDP-")
}

func hasExternal(outs []output) bool {
	for _, o := range outs {
		if !isLaptop(o.Name) {
			return true
		}
	}
	return false
}

func laptopEnabled(outs []output) bool {
	for _, o := range outs {
		if isLaptop(o.Name) {
			return o.Enabled
		}
	}
	return false
}

func applyMonitors(outs []output, enableLaptop bool) error {
	var args []string
	var posArgs []string
	xOffset := 0

	for _, o := range outs {
		if !isLaptop(o.Name) {
			continue
		}
		if !enableLaptop && hasExternal(outs) {
			args = append(args, "--output", o.Name, "--off")
			continue
		}
		args = append(args, "--output", o.Name, "--on")
		if o.HasMode {
			args = append(args, "--mode", fmt.Sprintf("%dx%d@%sHz", o.Best.W, o.Best.H, o.Best.HzStr))
			xOffset += int(math.Round(float64(o.Best.W) / laptopScale))
		}
		args = append(args, "--pos", "0,0", "--scale", strconv.FormatFloat(laptopScale, 'f', -1, 64))
		posArgs = append(posArgs, "--output", o.Name, "--pos", "0,0")
	}

	for _, o := range outs {
		if isLaptop(o.Name) {
			continue
		}
		args = append(args, "--output", o.Name, "--on")
		if o.HasMode {
			args = append(args, "--mode", fmt.Sprintf("%dx%d@%sHz", o.Best.W, o.Best.H, o.Best.HzStr))
		}
		pos := fmt.Sprintf("%d,0", xOffset)
		args = append(args, "--pos", pos, "--scale", "1")
		posArgs = append(posArgs, "--output", o.Name, "--pos", pos)
		if o.HasMode {
			xOffset += o.Best.W
		}
	}

	if len(args) == 0 {
		return nil
	}
	if err := exec.Command("wlr-randr", args...).Run(); err != nil {
		return err
	}
	if enableLaptop && hasExternal(outs) && len(posArgs) > 0 {
		// Reaplicar posiciones tras encender eDP-1; wlroots ignora --pos en salidas recien habilitadas.
		time.Sleep(100 * time.Millisecond)
		if err := exec.Command("wlr-randr", posArgs...).Run(); err != nil {
			return err
		}
	}
	setXwaylandPrimary(outs)
	return nil
}

func setXwaylandPrimary(outs []output) {
	target := ""
	for _, o := range outs {
		if !isLaptop(o.Name) {
			target = o.Name
			break
		}
	}
	if target == "" {
		for _, o := range outs {
			if isLaptop(o.Name) {
				target = o.Name
				break
			}
		}
	}
	if target == "" {
		return
	}
	// XWayland tarda un instante en re-sincronizar outputs tras wlr-randr y resetea --primary.
	time.Sleep(300 * time.Millisecond)
	_ = exec.Command("xrandr", "--output", target, "--primary").Run()
}

func setPowerProfile(profile string) {
	_ = exec.Command("powerprofilesctl", "set", profile).Run()
}

func notify(msg string) {
	_ = exec.Command("notify-send", "-u", "low", "-a", "Modo Gaming", msg).Run()
}

func refreshWaybar() {
	_ = exec.Command("pkill", "-RTMIN+8", "waybar").Run()
}

func runBoot() {
	var outs []output
	for i := 0; i < 20; i++ {
		var err error
		outs, err = parseWlrRandr()
		if err == nil && len(outs) > 0 {
			break
		}
		time.Sleep(250 * time.Millisecond)
	}
	if len(outs) == 0 {
		return
	}
	_ = applyMonitors(outs, true)
	setPowerProfile("balanced")
	refreshWaybar()
}

func runToggle() {
	outs, err := parseWlrRandr()
	if err != nil {
		return
	}
	if laptopEnabled(outs) {
		if !hasExternal(outs) {
			notify("󰍹 No hay monitor externo")
			return
		}
		_ = applyMonitors(outs, false)
		setPowerProfile("performance")
		notify("󰊴 Modo Gaming: solo externo + Performance")
	} else {
		_ = applyMonitors(outs, true)
		setPowerProfile("balanced")
		notify("󰍹 Modo Normal: 2 pantallas + Balanced")
	}
	refreshWaybar()
}

func runStatus() {
	outs, err := parseWlrRandr()
	type payload struct {
		Text    string `json:"text"`
		Tooltip string `json:"tooltip"`
		Class   string `json:"class"`
	}
	var p payload
	if err == nil && hasExternal(outs) && !laptopEnabled(outs) {
		p = payload{
			Text:    "󰊴",
			Tooltip: "Modo Gaming: solo externo + Performance\nClic: Modo Normal (2 pantallas)",
			Class:   "rec",
		}
	} else {
		p = payload{
			Text:    "󰍹",
			Tooltip: "Modo Normal: 2 pantallas\nClic: Modo Gaming (solo externo + Performance)",
			Class:   "on",
		}
	}
	_ = json.NewEncoder(os.Stdout).Encode(p)
}

func connectedExternals() string {
	matches, _ := filepath.Glob("/sys/class/drm/card*-*/status")
	var exts []string
	for _, p := range matches {
		base := filepath.Base(filepath.Dir(p))
		if strings.Contains(base, "-eDP-") {
			continue
		}
		b, err := os.ReadFile(p)
		if err == nil && strings.TrimSpace(string(b)) == "connected" {
			exts = append(exts, base)
		}
	}
	sort.Strings(exts)
	return strings.Join(exts, ",")
}

func ensureXwaylandPrimary() {
	if _, err := os.Stat("/tmp/.X11-unix/X0"); err != nil {
		return
	}
	out, err := exec.Command("xrandr", "--listmonitors").Output()
	if err != nil {
		return
	}
	var extName, extLine, lapName, lapLine string
	for _, line := range strings.Split(string(out), "\n") {
		fields := strings.Fields(line)
		if len(fields) < 4 || !strings.HasSuffix(fields[0], ":") {
			continue
		}
		name := fields[len(fields)-1]
		if isLaptop(name) {
			if lapName == "" {
				lapName = name
				lapLine = fields[1]
			}
		} else if extName == "" {
			extName = name
			extLine = fields[1]
		}
	}
	target, state := extName, extLine
	if target == "" {
		target, state = lapName, lapLine
	}
	if target == "" || strings.Contains(state, "*") {
		return
	}
	_ = exec.Command("xrandr", "--output", target, "--primary").Run()
}

func runWatch() {
	runBoot()
	prev := connectedExternals()

	go func() {
		ticker := time.NewTicker(2 * time.Second)
		defer ticker.Stop()
		for range ticker.C {
			ensureXwaylandPrimary()
		}
	}()

	for {
		cmd := exec.Command("udevadm", "monitor", "--udev", "--subsystem-match=drm")
		stdout, err := cmd.StdoutPipe()
		if err != nil {
			time.Sleep(2 * time.Second)
			continue
		}
		if err := cmd.Start(); err != nil {
			time.Sleep(2 * time.Second)
			continue
		}

		scanner := bufio.NewScanner(stdout)
		for scanner.Scan() {
			line := scanner.Text()
			if !strings.HasPrefix(line, "UDEV") {
				continue
			}
			// Esperar a que DRM y wlroots estabilicen los conectores tras hotplug.
			time.Sleep(400 * time.Millisecond)
			cur := connectedExternals()
			if cur == prev {
				continue
			}
			prev = cur

			var outs []output
			for i := 0; i < 6; i++ {
				var err error
				outs, err = parseWlrRandr()
				if err == nil && len(outs) > 0 {
					break
				}
				time.Sleep(200 * time.Millisecond)
			}
			if len(outs) == 0 {
				continue
			}
			_ = applyMonitors(outs, true)
			setPowerProfile("balanced")
			refreshWaybar()
			if cur != "" {
				notify("󰍹 Monitor externo conectado")
			} else {
				notify("󰍹 Monitor externo desconectado")
			}
		}

		_ = cmd.Wait()
		// Si Wayland cerró, terminar el watcher con la sesión.
		if _, err := parseWlrRandr(); err != nil {
			return
		}
		time.Sleep(time.Second)
	}
}
