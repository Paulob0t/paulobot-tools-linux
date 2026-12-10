package main

import (
	"context"
	"encoding/json"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"time"

	"pixel-tui/internal/cola"
)

type waybarOut struct {
	Text    string `json:"text"`
	Tooltip string `json:"tooltip,omitempty"`
	Class   string `json:"class,omitempty"`
}

var nextRe = regexp.MustCompile(`próxima\s+(\d{2}\s+[A-Za-z]{3}\s+\d{2}:\d{2})`)
var progressRe = regexp.MustCompile(`(\d+)/(\d+)`)

func formatETA(line string) string {
	m := nextRe.FindStringSubmatch(line)
	if len(m) < 2 {
		return ""
	}
	t, err := time.ParseInLocation("02 Jan 15:04", m[1], time.Local)
	if err != nil {
		return m[1]
	}
	now := time.Now()
	t = time.Date(now.Year(), t.Month(), t.Day(), t.Hour(), t.Minute(), 0, 0, time.Local)
	if t.Before(now.Add(-12 * time.Hour)) {
		t = t.AddDate(0, 0, 1)
	}
	d := time.Until(t)
	if d <= 0 {
		return "ahora"
	}
	mins := int(d.Minutes())
	if mins < 1 {
		return "<1m"
	}
	if mins < 60 {
		return fmt.Sprintf("%dm", mins)
	}
	return fmt.Sprintf("%dh%02dm", mins/60, mins%60)
}

func buildNodes(done, total int) string {
	if total <= 0 {
		return "○"
	}
	if total > 5 {
		// Escalar proporcionalmente a 5 nodos para mantener la barra compacta.
		// Con algo avanzado se pinta al menos un nodo; incompleto, nunca los 5.
		escalado := (done * 5) / total
		if done > 0 && escalado == 0 {
			escalado = 1
		}
		if done < total && escalado == 5 {
			escalado = 4
		}
		done = escalado
		total = 5
	}
	nodes := make([]string, total)
	for i := 0; i < total; i++ {
		if i < done {
			nodes[i] = "●"
		} else {
			nodes[i] = "○"
		}
	}
	return strings.Join(nodes, "─")
}

func runLista() string {
	// 5 s: --lista puede tardar si el servicio del bot está ocupado; con menos la barra se vacía.
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	out, err := exec.CommandContext(ctx, "agente-bot", "programar", "--lista").Output()
	if err != nil {
		return ""
	}
	return strings.TrimSpace(string(out))
}

func openPopup(raw string) {
	if exec.Command("pgrep", "-x", "commits-timeline").Run() == nil {
		return
	}
	dir := os.Getenv("HOME")
	// La carpeta real de la tarea viene en su --dir (p. ej. la carpeta de una cola de commits).
	for _, t := range cola.ParseLista(raw) {
		if t.Activa && t.Dir != "" {
			if st, err := os.Stat(t.Dir); err == nil && st.IsDir() {
				dir = t.Dir
				goto abrir
			}
		}
	}
	for _, ln := range strings.Split(raw, "\n") {
		if strings.Contains(ln, "[") && strings.Contains(ln, "activa]") {
			if idx := strings.Index(ln, "] "); idx >= 0 {
				rest := ln[idx+2:]
				if dot := strings.Index(rest, " ·"); dot > 0 {
					proj := strings.TrimSpace(rest[:dot])
					cand := filepath.Join("/mnt/Datos/Projects", proj)
					if st, err := os.Stat(cand); err == nil && st.IsDir() {
						dir = cand
					}
				}
			}
			break
		}
	}
abrir:
	tam := "124x11"
	if out, err := exec.Command(filepath.Join(os.Getenv("HOME"), ".local/bin/commits-timeline"), "--size", dir).Output(); err == nil {
		tam = strings.TrimSpace(string(out))
	}
	cmd := exec.Command("foot", "--app-id=commits-timeline", "--window-size-chars="+tam,
		"--title", "Commits: "+filepath.Base(dir),
		filepath.Join(os.Getenv("HOME"), ".local/bin/commits-timeline"), dir)
	_ = cmd.Start()
}

func main() {
	raw := runLista()
	if len(os.Args) > 1 && os.Args[1] == "open" {
		openPopup(raw)
		return
	}

	if raw == "" || strings.HasPrefix(raw, "Sin tareas") {
		_ = json.NewEncoder(os.Stdout).Encode(waybarOut{Text: ""})
		return
	}

	var activeLines []string
	var firstHeader string
	for _, ln := range strings.Split(raw, "\n") {
		t := strings.TrimSpace(ln)
		if t == "" {
			continue
		}
		if strings.Contains(t, "activa]") {
			if firstHeader == "" {
				firstHeader = t
			}
			activeLines = append(activeLines, t)
		} else if len(activeLines) > 0 && !strings.Contains(t, "terminada]") {
			activeLines = append(activeLines, "  "+t)
		}
	}

	if firstHeader == "" {
		_ = json.NewEncoder(os.Stdout).Encode(waybarOut{Text: ""})
		return
	}

	pangoEscape := strings.NewReplacer("&", "&amp;", "<", "&lt;", ">", "&gt;")
	eta := formatETA(firstHeader)

	// Tarea de cola de commits: el avance sale de cola.tsv (subidas / total), no de N/M.
	for _, t := range cola.ParseLista(raw) {
		if !t.Activa {
			continue
		}
		entradas, ok := cola.Leer(t.Dir)
		if !ok {
			break
		}
		subidas, total, falla := cola.Resumen(entradas)
		tip := []string{t.Header}
		for _, e := range entradas {
			marca := map[string]string{"subido": "✓", "commiteado": "◐", "error": "✗"}[e.Estado]
			if marca == "" {
				marca = "○"
			}
			linea := fmt.Sprintf("%s %s %s", marca, e.Bug, e.Repo)
			if e.Detalle != "" {
				linea += "  " + e.Detalle
			}
			tip = append(tip, linea)
		}
		out := waybarOut{Class: "active"}
		switch {
		case falla != nil:
			out.Text = fmt.Sprintf("󰜘 ✗ detenida %d/%d", subidas, total)
			out.Class = "error"
			tip = append(tip, "", "Cola detenida en "+falla.Nombre+": "+falla.Detalle)
		case total > 0 && subidas == total:
			out.Text = fmt.Sprintf("󰜘 %s %d/%d", buildNodes(subidas, total), subidas, total)
			out.Class = "done"
		default:
			out.Text = fmt.Sprintf("󰜘 %s %d/%d", buildNodes(subidas, total), subidas, total)
			if eta != "" {
				out.Text += " · " + eta
			}
		}
		out.Text = pangoEscape.Replace(out.Text)
		out.Tooltip = pangoEscape.Replace(strings.Join(tip, "\n"))
		_ = json.NewEncoder(os.Stdout).Encode(out)
		return
	}

	done, total := 0, 1
	if pm := progressRe.FindStringSubmatch(firstHeader); len(pm) == 3 {
		fmt.Sscanf(pm[1], "%d", &done)
		fmt.Sscanf(pm[2], "%d", &total)
	}
	text := "󰜘 " + buildNodes(done, total)
	if eta != "" {
		text += " · " + eta
	}

	_ = json.NewEncoder(os.Stdout).Encode(waybarOut{
		Text:    pangoEscape.Replace(text),
		Tooltip: pangoEscape.Replace(strings.Join(activeLines, "\n")),
		Class:   "active",
	})
}
