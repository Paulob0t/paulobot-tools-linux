// mascota: cuadrito ASCII que reacciona a los hooks de claude y agy.
// Lee $XDG_RUNTIME_DIR/mascota/$MASCOTA_ID.jsonl (lo escribe mascota-hook).
package main

import (
	"bufio"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"time"

	tea "github.com/charmbracelet/bubbletea"
	"github.com/charmbracelet/lipgloss"
)

type Evento struct {
	Motor   string `json:"motor"`
	Evento  string `json:"evento"`
	Tool    string `json:"tool"`
	Archivo string `json:"archivo"`
	Cmd     string `json:"cmd"`
	Detalle string `json:"detalle"`
	Lineas  int    `json:"lineas"`
}

type estado string

const (
	idle        estado = "ESPERANDO"
	pensando    estado = "PENSANDO"
	leyendo     estado = "LEYENDO"
	editando    estado = "PROGRAMANDO"
	escribiendo estado = "CREANDO"
	bash        estado = "TERMINAL"
	git         estado = "GIT"
	probando    estado = "PROBANDO"
	compilando  estado = "COMPILANDO"
	instalando  estado = "INSTALANDO"
	buscando    estado = "BUSCANDO"
	web         estado = "INTERNET"
	ayudante    estado = "SUBAGENTE"
	pregunta    estado = "PREGUNTA"
	listo       estado = "LISTO"
)

var colorMotor = map[string]lipgloss.Color{
	"claude": lipgloss.Color("#D97757"),
	"agy":    lipgloss.Color("#4E8CF5"),
}

type tickMsg time.Time
type eventoMsg Evento

// Accion es lo que se muestra: título (qué hace), objeto (sobre qué) y
// una línea corta para el historial.
type accion struct {
	est      estado
	titulo   string
	objeto   string
	historia string
}

type modelo struct {
	motor    string
	act      accion
	hist     []string
	frame    int
	inicio   time.Time
	ultimo   time.Time
	ancho    int
	alto     int
	editados map[string]bool
	comandos int
	eventos  <-chan Evento
}

var (
	reGit     = regexp.MustCompile(`(^|[;&|]\s*)git\s+(\w+)`)
	reTest    = regexp.MustCompile(`\b(go test|pytest|npm (run )?test|cargo test|jest|vitest|bun test|make test)\b`)
	reBuild   = regexp.MustCompile(`\b(go build|cargo build|npm run build|make|tsc|gcc|g\+\+|vite build)\b`)
	reInstall = regexp.MustCompile(`\b(pacman|paru|yay|npm (i|install)|pnpm (i|add|install)|pip install|uv (add|pip)|go get|cargo add|go mod tidy)\b`)
)

func corta(s string, n int) string {
	s = strings.Join(strings.Fields(s), " ")
	r := []rune(s)
	if len(r) > n {
		return string(r[:n-1]) + "…"
	}
	return s
}

func clasificar(e Evento) accion {
	t := strings.ToLower(e.Tool)
	base := filepath.Base(e.Archivo)
	if e.Archivo == "" {
		base = ""
	}
	switch e.Evento {
	case "UserPromptSubmit", "PreInvocation":
		return accion{pensando, "Pensando en tu pedido", "", ""}
	case "Stop":
		return accion{listo, "¡Terminé!", "Tu turno", "✓ terminó"}
	case "Notification":
		return accion{pregunta, "Necesito tu atención", "Revisa la terminal", "! pidió atención"}
	case "PostToolUse":
		return accion{pensando, "Pensando qué sigue", "", ""}
	}
	switch {
	case strings.Contains(t, "askuser") || strings.Contains(t, "ask_question") || strings.Contains(t, "question"):
		return accion{pregunta, "Tengo una pregunta", "Responde abajo", "? preguntó"}
	case strings.Contains(t, "todo") || strings.Contains(t, "task_boundary") || strings.Contains(t, "plan"):
		return accion{pensando, "Organizando pendientes", "Lista de tareas", "☰ armó pendientes"}
	case t == "task" || t == "agent" || strings.Contains(t, "subagent"):
		return accion{ayudante, "Mandó un ayudante", corta(e.Detalle, 30), "» subagente: " + corta(e.Detalle, 18)}
	case strings.Contains(t, "web") || strings.Contains(t, "fetch") || strings.Contains(t, "url") || strings.Contains(t, "browser"):
		return accion{web, "Buscando en internet", corta(e.Detalle, 30), "@ web: " + corta(e.Detalle, 22)}
	case strings.Contains(t, "grep") || strings.Contains(t, "glob") || strings.Contains(t, "search") || strings.Contains(t, "find") || strings.Contains(t, "ls") || strings.Contains(t, "list"):
		obj := e.Detalle
		if obj == "" {
			obj = base
		}
		return accion{buscando, "Buscando en el código", "\"" + corta(obj, 28) + "\"", "⌕ buscó " + corta(obj, 20)}
	case strings.Contains(t, "read") || strings.Contains(t, "view"):
		return accion{leyendo, "Leyendo archivo", base, "▤ leyó " + base}
	case t == "write" || strings.Contains(t, "write_to_file") || strings.Contains(t, "create"):
		return accion{escribiendo, "Creando archivo nuevo", base, "+ creó " + base}
	case strings.Contains(t, "edit") || strings.Contains(t, "replace") || strings.Contains(t, "write"):
		return accion{editando, "Programando", base, "✎ editó " + base}
	case strings.Contains(t, "bash") || strings.Contains(t, "command") || strings.Contains(t, "terminal") || strings.Contains(t, "shell"):
		c := e.Cmd
		switch {
		case reGit.MatchString(c):
			sub := reGit.FindStringSubmatch(c)[2]
			return accion{git, "Usando git: " + sub, corta(c, 30), "⎇ git " + sub}
		case reTest.MatchString(c):
			return accion{probando, "Corriendo pruebas", corta(c, 30), "✓? tests: " + corta(c, 18)}
		case reInstall.MatchString(c):
			return accion{instalando, "Instalando paquetes", corta(c, 30), "⬇ " + corta(c, 22)}
		case reBuild.MatchString(c):
			return accion{compilando, "Compilando", corta(c, 30), "⚙ " + corta(c, 22)}
		}
		return accion{bash, "Usando la terminal", "$ " + corta(c, 28), "$ " + corta(c, 24)}
	case t != "":
		return accion{pensando, "Usando " + e.Tool, corta(e.Detalle, 30), "· " + e.Tool}
	}
	return accion{pensando, "Pensando", "", ""}
}

func tick() tea.Cmd {
	return tea.Tick(350*time.Millisecond, func(t time.Time) tea.Msg { return tickMsg(t) })
}

func esperar(ch <-chan Evento) tea.Cmd {
	return func() tea.Msg { return eventoMsg(<-ch) }
}

func (m modelo) Init() tea.Cmd { return tea.Batch(tick(), esperar(m.eventos)) }

func (m modelo) Update(msg tea.Msg) (tea.Model, tea.Cmd) {
	switch msg := msg.(type) {
	case tea.KeyMsg:
		if msg.String() == "q" || msg.String() == "ctrl+c" {
			return m, tea.Quit
		}
	case tea.WindowSizeMsg:
		m.ancho, m.alto = msg.Width, msg.Height
	case tickMsg:
		m.frame++
		// Vuelve a idle tras 30s sin eventos (salvo pregunta).
		if m.act.est != idle && m.act.est != pregunta && time.Since(m.ultimo) > 30*time.Second {
			m.act = accion{idle, "Esperando", "Escríbeme algo", ""}
		}
		return m, tick()
	case eventoMsg:
		e := Evento(msg)
		if e.Motor != "" {
			m.motor = e.Motor
		}
		m.act = clasificar(e)
		m.ultimo = time.Now()
		return m, esperar(m.eventos)
	}
	return m, nil
}

func (m modelo) View() string {
	col, ok := colorMotor[m.motor]
	if !ok {
		col = lipgloss.Color("7")
	}
	w := m.ancho
	if w < 24 {
		w = 24
	}
	motor := lipgloss.NewStyle().Bold(true).Foreground(lipgloss.Color("0")).Background(col).
		Render(" " + strings.ToUpper(m.motor) + " ")
	est := lipgloss.NewStyle().Bold(true).Foreground(col).Render(" " + string(m.act.est))
	dur := lipgloss.NewStyle().Faint(true).Render(time.Since(m.inicio).Round(time.Minute).String())
	hueco := w - lipgloss.Width(motor+est) - lipgloss.Width(dur)
	if hueco < 1 {
		hueco = 1
	}
	cabecera := motor + est + strings.Repeat(" ", hueco) + dur
	arte := lipgloss.NewStyle().Foreground(col).Render(escena(m.act.est, m.frame, m.act.objeto))
	titulo := lipgloss.NewStyle().Bold(true).Render(corta(m.act.titulo, w))
	// Gato y título centrados en lo que queda debajo de la cabecera.
	cuerpo := lipgloss.JoinVertical(lipgloss.Center, arte, "", titulo)
	alto := m.alto - 1
	if alto < lipgloss.Height(cuerpo) {
		alto = lipgloss.Height(cuerpo)
	}
	return lipgloss.JoinVertical(lipgloss.Left, cabecera,
		lipgloss.Place(w, alto, lipgloss.Center, lipgloss.Center, cuerpo))
}

// seguir lee el archivo de eventos como tail -f.
func seguir(ruta string, ch chan<- Evento) {
	f, err := os.OpenFile(ruta, os.O_CREATE|os.O_RDONLY, 0o600)
	if err != nil {
		return
	}
	f.Seek(0, io.SeekEnd)
	r := bufio.NewReader(f)
	pend := ""
	for {
		trozo, err := r.ReadString('\n')
		pend += trozo
		if err != nil {
			time.Sleep(100 * time.Millisecond)
			continue
		}
		var e Evento
		if json.Unmarshal([]byte(pend), &e) == nil {
			ch <- e
		}
		pend = ""
	}
}

// fijarEsquina mantiene el pane flotante en la esquina superior derecha.
// Cada segundo compara posición y tamaño de ventana; si cambiaron, lo recoloca.
func fijarEsquina() {
	pane := os.Getenv("TMUX_PANE")
	if pane == "" {
		return
	}
	pos := func() string {
		out, _ := exec.Command("tmux", "display", "-p", "-t", pane,
			"#{pane_left} #{pane_top} #{window_width} #{window_height}").Output()
		return string(out)
	}
	ultimo := ""
	for {
		if p := pos(); p != ultimo {
			exec.Command("tmux", "move-pane", "-t", pane, "-P", "top-right").Run()
			ultimo = pos()
		}
		time.Sleep(time.Second)
	}
}

func main() {
	motor := "claude"
	if len(os.Args) > 1 {
		motor = os.Args[1]
	}
	base := os.Getenv("XDG_RUNTIME_DIR")
	if base == "" {
		base = "/tmp"
	}
	dir := filepath.Join(base, "mascota")
	os.MkdirAll(dir, 0o700)
	go fijarEsquina()
	ch := make(chan Evento, 64)
	id := os.Getenv("MASCOTA_ID")
	if id == "" {
		id = "events"
	}
	go seguir(filepath.Join(dir, id+".jsonl"), ch)

	m := modelo{motor: motor, act: accion{idle, "Hola, soy " + motor, "Escríbeme algo", ""}, inicio: time.Now(), ultimo: time.Now(), eventos: ch}
	if _, err := tea.NewProgram(m).Run(); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}
