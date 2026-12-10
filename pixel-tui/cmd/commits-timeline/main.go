package main

import (
	"context"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"sync"
	"time"

	"pixel-tui/internal/cola"
	"pixel-tui/internal/tui"
)

type commitItem struct {
	hash  string
	msg   string
	state string // "subido", "HEAD", "pendiente", "error"
	repo  string // cola: "back" | "front"
	bug   string // cola: QA-06
}

type snapshot struct {
	task      string
	isGit     bool
	repoLabel string
	commits   []commitItem
	esCola    bool
	fuente    string // "2/3" cuando hay varias colas para Tab
}

var prefixRe = regexp.MustCompile(`^[a-zA-Z]+(\([^)]+\))?:\s*`)

func runCmd(dir string, name string, args ...string) (int, string) {
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Second)
	defer cancel()
	cmd := exec.CommandContext(ctx, name, args...)
	if dir != "" {
		cmd.Dir = dir
	}
	out, err := cmd.Output()
	if err != nil {
		return 1, strings.TrimSpace(string(out))
	}
	return 0, strings.TrimSpace(string(out))
}

func fetchTask() string {
	rc, out := runCmd("", "agente-bot", "programar", "--lista")
	if rc != 0 || out == "" {
		return "sin tareas"
	}
	for _, ln := range strings.Split(out, "\n") {
		ln = strings.TrimSpace(ln)
		if ln != "" {
			return ln
		}
	}
	return "sin tareas"
}

func parseGit(out, state string) []commitItem {
	var items []commitItem
	for _, ln := range strings.Split(out, "\n") {
		if ln == "" {
			continue
		}
		parts := strings.SplitN(ln, "\x1f", 2)
		if len(parts) == 2 {
			items = append(items, commitItem{hash: parts[0], msg: parts[1], state: state})
		}
	}
	return items
}

type subRepo struct {
	path  string
	name  string
	ahead int
	ts    int64
}

func resolveGitRepo(root string, idx int) (string, string, int) {
	if rc, _ := runCmd("", "git", "-C", root, "rev-parse", "--git-dir"); rc == 0 {
		abs, err := filepath.Abs(root)
		if err != nil {
			abs = root
		}
		return root, filepath.Base(abs), 1
	}

	entries, err := os.ReadDir(root)
	if err != nil {
		return root, filepath.Base(root), 0
	}

	var repos []subRepo
	for _, e := range entries {
		if !e.IsDir() || strings.HasPrefix(e.Name(), ".") {
			continue
		}
		sub := filepath.Join(root, e.Name())
		if _, err := os.Stat(filepath.Join(sub, ".git")); err != nil {
			continue
		}
		ahead := 0
		if rc, out := runCmd("", "git", "-C", sub, "rev-list", "--count", "@{u}..HEAD"); rc == 0 {
			ahead, _ = strconv.Atoi(out)
		}
		var ts int64
		if rc, out := runCmd("", "git", "-C", sub, "log", "-1", "--format=%ct"); rc == 0 {
			ts, _ = strconv.ParseInt(out, 10, 64)
		}
		repos = append(repos, subRepo{path: sub, name: e.Name(), ahead: ahead, ts: ts})
	}
	if len(repos) == 0 {
		return root, filepath.Base(root), 0
	}

	// Priorizar repos con commits pendientes de push; si ninguno tiene, el más reciente.
	var active []subRepo
	for _, r := range repos {
		if r.ahead > 0 {
			active = append(active, r)
		}
	}
	if len(active) == 0 {
		active = repos
	}
	sort.Slice(active, func(i, j int) bool {
		if active[i].ahead != active[j].ahead {
			return active[i].ahead > active[j].ahead
		}
		return active[i].ts > active[j].ts
	})

	sel := active[idx%len(active)]
	label := filepath.Base(root) + " / " + sel.name
	if len(active) > 1 {
		label = fmt.Sprintf("%s (%d pend)", label, sel.ahead)
	}
	return sel.path, label, len(active)
}

func fetchCommits(repoDir string, maxNodes int) (bool, []commitItem) {
	if rc, _ := runCmd("", "git", "-C", repoDir, "rev-parse", "--git-dir"); rc != 0 {
		return false, nil
	}

	hasU, _ := runCmd("", "git", "-C", repoDir, "rev-parse", "--abbrev-ref", "@{u}")
	var pending, pushed []commitItem

	if hasU == 0 {
		_, outP := runCmd("", "git", "-C", repoDir, "log", "--reverse", "--format=%h\x1f%s", "@{u}..HEAD")
		pending = parseGit(outP, "pendiente")
		pushedCount := 3
		if len(pending) == 0 {
			pushedCount = min(5, maxNodes)
		}
		_, outS := runCmd("", "git", "-C", repoDir, "log", "--reverse", fmt.Sprintf("-n%d", pushedCount), "--format=%h\x1f%s", "@{u}")
		pushed = parseGit(outS, "subido")
	} else {
		_, outH := runCmd("", "git", "-C", repoDir, "log", "--reverse", fmt.Sprintf("-n%d", min(5, maxNodes)), "--format=%h\x1f%s", "HEAD")
		pushed = parseGit(outH, "subido")
	}

	if len(pushed) > 0 {
		pushed[len(pushed)-1].state = "HEAD"
	}

	all := append(pushed, pending...)
	if len(all) > maxNodes {
		keepPushed := min(2, len(pushed))
		availPend := max(0, maxNodes-keepPushed)
		if len(pending) > availPend {
			pending = pending[len(pending)-availPend:]
		}
		all = append(pushed[len(pushed)-keepPushed:], pending...)
	}
	return true, all
}

func shortLabel(msg string, maxLen int) string {
	clean := strings.TrimSpace(prefixRe.ReplaceAllString(msg, ""))
	r := []rune(clean)
	if len(r) <= maxLen {
		return clean
	}
	if maxLen <= 1 {
		return "…"
	}
	return string(r[:maxLen-1]) + "…"
}

func nodeStyle(state string, selected bool) (string, string) {
	if selected {
		switch state {
		case "error":
			return tui.Red, "✖"
		case "pendiente":
			return tui.Yellow, "◈"
		case "HEAD":
			return tui.BCyan, "◆"
		default:
			return tui.Green, "◆"
		}
	}
	switch state {
	case "error":
		return tui.Red, "✗"
	case "pendiente":
		return tui.Yellow, "○"
	case "HEAD":
		return tui.BCyan, "◉"
	default:
		return tui.Green, "●"
	}
}

func renderCompactRow(commits []commitItem, innerW int, selIdx int) []string {
	n := len(commits)
	cellW := max(8, (innerW-4)/n)
	gap := cellW - 1
	graphW := n + (n-1)*gap
	padL := max(1, (innerW-graphW)/2)
	textPadL := max(0, padL-gap/2)

	var rNode, rHash strings.Builder
	rNode.WriteString(strings.Repeat(" ", padL))
	rHash.WriteString(strings.Repeat(" ", textPadL))

	for i, c := range commits {
		col, sym := nodeStyle(c.state, i == selIdx)
		rNode.WriteString(col + sym + tui.Reset)
		if i < n-1 {
			rNode.WriteString(tui.Dim + strings.Repeat("─", gap) + tui.Reset)
		}
		h := c.hash
		if len(h) > 7 {
			h = h[:7]
		}
		hStyle := col
		if i == selIdx {
			hStyle = "\x1b[1;4m" + col
		}
		rHash.WriteString(hStyle + tui.CenterText(h, cellW) + tui.Reset)
	}
	return []string{rNode.String(), rHash.String()}
}

func renderDragon(commits []commitItem, innerW int, selIdx int) []string {
	n := len(commits)
	topN := (n + 1) / 2
	botN := n - topN

	// Reservar 4 columnas a la derecha para la curva del dragón (─╮ / │ / ─╯).
	usableW := innerW - 6
	cellW := max(8, usableW/topN)
	gap := cellW - 1
	graphW := topN + (topN-1)*gap
	padL := max(2, (usableW-graphW)/2+1)
	textPadL := max(0, padL-gap/2)

	var r1, h1, r2, h2 strings.Builder
	r1.WriteString(strings.Repeat(" ", padL))
	h1.WriteString(strings.Repeat(" ", textPadL))

	for i := 0; i < topN; i++ {
		c := commits[i]
		col, sym := nodeStyle(c.state, i == selIdx)
		r1.WriteString(col + sym + tui.Reset)
		if i < topN-1 {
			r1.WriteString(tui.Dim + strings.Repeat("─", gap) + tui.Reset)
		}
		h := c.hash
		if len(h) > 7 {
			h = h[:7]
		}
		hStyle := col
		if i == selIdx {
			hStyle = "\x1b[1;4m" + col
		}
		h1.WriteString(hStyle + tui.CenterText(h, cellW) + tui.Reset)
	}
	r1.WriteString(tui.Dim + "──╮" + tui.Reset)
	h1Pad := max(1, tui.VisibleLen(r1.String())-1-tui.VisibleLen(h1.String()))
	h1.WriteString(strings.Repeat(" ", h1Pad) + tui.Dim + "│" + tui.Reset)

	// Fila inferior en reversa (der -> izq) para formar la serpiente/dragón.
	emptyCols := topN - botN
	r2.WriteString(strings.Repeat(" ", padL))
	h2.WriteString(strings.Repeat(" ", textPadL))
	for i := 0; i < emptyCols; i++ {
		r2.WriteString(strings.Repeat(" ", cellW))
		h2.WriteString(strings.Repeat(" ", cellW))
	}
	for i := n - 1; i >= topN; i-- {
		c := commits[i]
		col, sym := nodeStyle(c.state, i == selIdx)
		r2.WriteString(col + sym + tui.Reset)
		if i > topN {
			r2.WriteString(tui.Dim + strings.Repeat("─", gap) + tui.Reset)
		}
		h := c.hash
		if len(h) > 7 {
			h = h[:7]
		}
		hStyle := col
		if i == selIdx {
			hStyle = "\x1b[1;4m" + col
		}
		h2.WriteString(hStyle + tui.CenterText(h, cellW) + tui.Reset)
	}
	r2.WriteString(tui.Dim + "──╯" + tui.Reset)

	return []string{r1.String(), h1.String(), r2.String(), h2.String()}
}

func renderTimeline(commits []commitItem, innerW int, selIdx int) []string {
	if len(commits) == 0 {
		msg := "sin commits aún"
		pad := max(0, (innerW-len([]rune(msg)))/2)
		return []string{strings.Repeat(" ", pad) + tui.Dim + msg + tui.Reset}
	}

	n := len(commits)
	if n >= 9 {
		lines := renderDragon(commits, innerW, selIdx)
		if selIdx >= 0 && selIdx < n {
			c := commits[selIdx]
			col, _ := nodeStyle(c.state, true)
			lines = append(lines, "", fmt.Sprintf(" %s▸%s %s%s%s  %s", tui.BCyan, tui.Reset, col, c.hash, tui.Reset, c.msg))
		}
		return lines
	}
	if n >= 6 {
		lines := renderCompactRow(commits, innerW, selIdx)
		if selIdx >= 0 && selIdx < n {
			c := commits[selIdx]
			col, _ := nodeStyle(c.state, true)
			lines = append(lines, "", fmt.Sprintf(" %s▸%s %s%s%s  %s", tui.BCyan, tui.Reset, col, c.hash, tui.Reset, c.msg))
		}
		return lines
	}
	spriteW := 4
	gap := 0
	if n > 1 {
		gap = (innerW - 8 - n*spriteW) / (n - 1)
		gap = max(6, min(14, gap))
	}
	step := spriteW + gap
	graphW := n*spriteW + (n-1)*gap
	padL := max(1, (innerW-graphW)/2)
	cellW := min(step, (innerW-2)/n)
	textPadL := max(0, padL-(cellW-spriteW)/2)

	var rTop, rMid, rBot, rHash, rMsg strings.Builder
	rTop.WriteString(strings.Repeat(" ", padL))
	rMid.WriteString(strings.Repeat(" ", padL))
	rBot.WriteString(strings.Repeat(" ", padL))
	rHash.WriteString(strings.Repeat(" ", textPadL))
	rMsg.WriteString(strings.Repeat(" ", textPadL))

	labelW := max(6, cellW-2)

	for i, c := range commits {
		col, t, m, b := tui.Green, "⢀⣴⣷⡄", "⣾⡿⢿⣷", "⠈⠻⠿⠋"
		switch c.state {
		case "pendiente":
			col, t, m, b = tui.Yellow, "⢀⣴⣷⡄", "⣾⠋⠙⣷", "⠈⠻⠿⠋"
		case "HEAD":
			col, t, m, b = tui.BCyan, "⢀⣴⣷⡄", "⣾⡿⢿⣷", "⠈⠻⠿⠋"
		}

		rTop.WriteString(col + t + tui.Reset)
		rMid.WriteString(col + m + tui.Reset)
		rBot.WriteString(col + b + tui.Reset)

		if i < n-1 {
			rTop.WriteString(strings.Repeat(" ", gap))
			rMid.WriteString(tui.Dim + strings.Repeat("─", gap) + tui.Reset)
			rBot.WriteString(strings.Repeat(" ", gap))
		}

		h := c.hash
		if len(h) > 7 {
			h = h[:7]
		}
		rHash.WriteString(col + tui.CenterText(h, cellW) + tui.Reset)
		rMsg.WriteString(tui.Dim + tui.CenterText(shortLabel(c.msg, labelW), cellW) + tui.Reset)
	}

	return []string{rTop.String(), rMid.String(), rBot.String(), rHash.String(), rMsg.String()}
}

// Insignia del repo en la cola: B (back) magenta, F (front) azul.
func repoBadge(repo string) string {
	if strings.HasPrefix(repo, "b") {
		return "\x1b[1;35mB" + tui.Reset
	}
	return "\x1b[1;34mF" + tui.Reset
}

// Cola como línea de tiempo vertical estilo git graph: un carril por repo (B izquierda,
// F derecha). Cada carril es una línea continua entre su primer y último commit; lo ya subido
// va sólido y lo pendiente punteado. La ventana sigue a la selección cuando no caben todas.
func renderLista(commits []commitItem, innerW, alto, selIdx int) []string {
	if len(commits) == 0 {
		return []string{"  " + tui.Dim + "cola vacía" + tui.Reset}
	}
	n := len(commits)
	carril := func(c commitItem) int {
		if strings.HasPrefix(c.repo, "b") {
			return 0
		}
		return 1
	}
	colCarril := [2]string{"\x1b[35m", "\x1b[34m"}
	// Primer y último índice de cada carril, y si hay algo subido después (tramo sólido).
	primero, ultimo, ultSubido := [2]int{-1, -1}, [2]int{-1, -1}, [2]int{-1, -1}
	for i, c := range commits {
		k := carril(c)
		if primero[k] < 0 {
			primero[k] = i
		}
		ultimo[k] = i
		if c.state == "subido" || c.state == "HEAD" {
			ultSubido[k] = i
		}
	}
	// Tramo de carril entre filas (i activa si el carril pasa por i).
	tramo := func(k, i int) string {
		if primero[k] < 0 || i < primero[k] || i > ultimo[k] {
			return " "
		}
		if i < ultSubido[k] {
			return colCarril[k] + "│" + tui.Reset
		}
		return colCarril[k] + tui.Dim + "┊" + tui.Reset
	}

	alto = max(1, alto)
	inicio := 0
	if n > alto {
		inicio = min(max(0, selIdx-alto/2), n-alto)
	}
	fin := min(n, inicio+alto)
	bugW := 6
	for _, c := range commits {
		bugW = max(bugW, len([]rune(c.bug)))
	}
	var out []string
	for i := inicio; i < fin; i++ {
		c := commits[i]
		k := carril(c)
		col, sym := nodeStyle(c.state, i == selIdx)
		cursor := "  "
		if i == selIdx {
			cursor = tui.BCyan + "▸ " + tui.Reset
		}
		// Dos carriles: el nodo va en su carril y una rama ─ lo une a la etiqueta.
		var g string
		if k == 0 {
			cruce := "─"
			if tramo(1, i) != " " {
				cruce = "┼"
			}
			g = col + sym + tui.Reset + colCarril[0] + tui.Dim + "─" + cruce + "──" + tui.Reset
		} else {
			g = tramo(0, i) + " " + col + sym + tui.Reset + colCarril[1] + tui.Dim + "──" + tui.Reset
		}
		hash := "·······"
		if c.state == "subido" || c.state == "HEAD" {
			hash = c.hash
			if len(hash) > 7 {
				hash = hash[:7]
			}
		}
		bug := c.bug + strings.Repeat(" ", bugW-len([]rune(c.bug)))
		prefijo := fmt.Sprintf("%s%s %s %s%s%s  %s%s%s  ", cursor, g, repoBadge(c.repo),
			col, bug, tui.Reset, tui.Dim, hash, tui.Reset)
		restante := max(4, innerW-tui.VisibleLen(prefijo)-1)
		msg := c.msg
		if r := []rune(msg); len(r) > restante {
			msg = string(r[:restante-1]) + "…"
		}
		if i == selIdx {
			msg = "\x1b[1m" + msg + tui.Reset
		} else if c.state == "subido" {
			msg = tui.Dim + msg + tui.Reset
		}
		out = append(out, prefijo+msg)
	}
	if inicio > 0 || fin < n {
		out = append(out, fmt.Sprintf("  %s%d-%d de %d · ↑/↓%s", tui.Dim, inicio+1, fin, n, tui.Reset))
	}
	return out
}

func buildFrame(repoDir string, snap snapshot, selIdx int) string {
	cols, lines := tui.TermSize(82, 13)
	cols = max(44, cols)
	lines = max(11, lines)
	innerW := cols - 2
	hline := strings.Repeat("─", innerW)

	absDir, err := filepath.Abs(repoDir)
	if err != nil {
		absDir = repoDir
	}
	repoName := snap.repoLabel
	if repoName == "" {
		repoName = filepath.Base(absDir)
	}
	now := time.Now().Format("15:04:05")
	hdrLeft := " ▌ " + repoName
	// El nombre de la tarea solo se agrega si el encabezado no lo dice ya (repos git).
	if f := strings.TrimSpace(strings.TrimPrefix(snap.fuente, repoName)); f != "" {
		hdrLeft += " [" + f + "]"
	}
	hdrGap := max(1, innerW-len([]rune(hdrLeft))-len(now)-1)
	header := tui.BCyan + hdrLeft + tui.Reset + strings.Repeat(" ", hdrGap) + tui.Cyan + now + tui.Reset + " "

	rows := []string{
		tui.BCyan + "╭" + hline + "╮" + tui.Reset,
		tui.BoxLine(header, innerW),
	}

	var body []string
	if !snap.isGit {
		msg := fmt.Sprintf("(%s no es repo git)", repoDir)
		pad := max(0, (innerW-len([]rune(msg)))/2)
		body = []string{strings.Repeat(" ", pad) + tui.Dim + msg + tui.Reset}
	} else if snap.esCola {
		body = renderLista(snap.commits, innerW, max(1, lines-5), selIdx)
	} else {
		body = renderTimeline(snap.commits, innerW, selIdx)
	}

	avail := max(1, lines-4)
	topEmpty := max(0, (avail-len(body))/2)
	if snap.esCola {
		topEmpty = 0
	}
	for i := 0; i < topEmpty; i++ {
		rows = append(rows, tui.BoxLine("", innerW))
	}
	for _, b := range body {
		if len(rows) < lines-2 {
			rows = append(rows, tui.BoxLine(b, innerW))
		}
	}
	for len(rows) < lines-2 {
		rows = append(rows, tui.BoxLine("", innerW))
	}

	hint := "←/→ msg · r sync · q salir"
	if snap.esCola {
		hint = "↑/↓ mover · r sync · q salir"
	}
	if strings.Contains(snap.fuente, "/") {
		hint = "tab cola · " + hint
	}
	taskMax := max(10, innerW-len([]rune(hint))-4)
	task := snap.task
	if tr := []rune(task); len(tr) > taskMax {
		task = string(tr[:taskMax-1]) + "…"
	}
	ftrGap := max(1, innerW-len([]rune(task))-len([]rune(hint))-2)
	footer := " " + tui.Dim + task + tui.Reset + strings.Repeat(" ", ftrGap) + tui.Dim + hint + tui.Reset + " "

	rows = append(rows, tui.BoxLine(footer, innerW))
	rows = append(rows, tui.BCyan+"╰"+hline+"╯"+tui.Reset)
	return "\x1b[H" + strings.Join(rows, "\n")
}

// Cola de commits (cola.tsv): cada entrada es un nodo. Subido = verde, commiteado = HEAD,
// pendiente = amarillo, error = rojo. El commit se crea al subir, así que una entrada pendiente
// no tiene hash: se muestra su bug y repo.
func fetchCola(dir string, maxNodes int) (snapshot, bool) {
	entradas, ok := cola.Leer(dir)
	if !ok {
		return snapshot{}, false
	}
	subidas, total, falla := cola.Resumen(entradas)
	items := make([]commitItem, 0, len(entradas))
	for _, e := range entradas {
		estado := map[string]string{"subido": "subido", "commiteado": "HEAD", "error": "error"}[e.Estado]
		if estado == "" {
			estado = "pendiente"
		}
		hash := e.Detalle
		if estado == "pendiente" || estado == "error" || hash == "" {
			hash = strings.ReplaceAll(e.Bug, "QA-", "QA") + string([]rune(e.Repo)[:1])
		}
		msg := e.Bug + " " + e.Repo
		if e.Asunto != "" {
			msg = e.Bug + " " + strings.TrimSpace(prefixRe.ReplaceAllString(e.Asunto, ""))
		}
		if estado == "error" {
			msg = e.Bug + " ✗ " + e.Detalle
		}
		if e.Asunto != "" {
			msg = e.Asunto
		}
		if estado == "error" {
			msg = "✗ " + e.Detalle
		}
		items = append(items, commitItem{hash: hash, msg: msg, state: estado, repo: e.Repo, bug: e.Bug})
	}
	label := fmt.Sprintf("cola de commits · %d/%d subidos", subidas, total)
	if falla != nil {
		label += " · DETENIDA"
	}
	return snapshot{task: fetchTask(), isGit: true, repoLabel: label, commits: items, esCola: true}, true
}

func doFetch(repoDir string, subIdx int) (snapshot, int) {
	cols, _ := tui.TermSize(82, 13)
	// En modo dragón (2 filas) caben hasta ~16 nodos legibles en 82 cols.
	maxNodes := max(6, min(16, ((max(44, cols)-8)/8)*2))
	if snap, ok := fetchCola(repoDir, maxNodes); ok {
		return snap, 1
	}
	targetDir, label, count := resolveGitRepo(repoDir, subIdx)
	isGit, commits := fetchCommits(targetDir, maxNodes)
	return snapshot{task: fetchTask(), isGit: isGit, repoLabel: label, commits: commits}, count
}

func defaultSelIdx(commits []commitItem) int {
	for i, c := range commits {
		if c.state == "pendiente" || c.state == "error" {
			return i
		}
	}
	if len(commits) > 0 {
		return len(commits) - 1
	}
	return 0
}

// Tamaño de ventana (COLSxFILAS) que pide la cola: una fila por commit más marco, encabezado y
// pie, entre 11 y 32 filas. Lo usan los lanzadores para que la ventana se adapte a la cola.
func tamanoVentana(dir string) string {
	filas := 11
	if entradas, ok := cola.Leer(dir); ok {
		filas = max(11, min(32, len(entradas)+5))
	}
	return fmt.Sprintf("124x%d", filas)
}

// fuentes son las carpetas entre las que cambia Tab: la inicial y el --dir de cada tarea de
// `agente-bot programar --lista` (activa o no), sin repetir y solo si existen.
func fuentes(inicial string) []string {
	var dirs []string
	vistos := map[string]bool{}
	agregar := func(d string) {
		abs, err := filepath.Abs(d)
		if err != nil {
			return
		}
		if st, err := os.Stat(abs); err != nil || !st.IsDir() || vistos[abs] {
			return
		}
		vistos[abs] = true
		dirs = append(dirs, abs)
	}
	agregar(inicial)
	if rc, out := runCmd("", "agente-bot", "programar", "--lista"); rc == 0 {
		for _, t := range cola.ParseLista(out) {
			if t.Dir != "" {
				agregar(t.Dir)
			}
		}
	}
	if len(dirs) == 0 {
		dirs = []string{inicial}
	}
	return dirs
}

func main() {
	if len(os.Args) > 2 && os.Args[1] == "--size" {
		fmt.Println(tamanoVentana(os.Args[2]))
		return
	}
	repoDir := "."
	if len(os.Args) > 1 && os.Args[1] != "" {
		repoDir = os.Args[1]
	} else if wd, err := os.Getwd(); err == nil {
		repoDir = wd
	}

	subIdx := 0
	isTTY := tui.IsTTY()
	dirs := fuentes(repoDir)
	dirIdx := 0
	repoDir = dirs[0]
	var mu sync.Mutex
	dirActual := func() string {
		mu.Lock()
		defer mu.Unlock()
		return repoDir
	}
	fetch := func() snapshot {
		mu.Lock()
		d, i, n := repoDir, dirIdx, len(dirs)
		mu.Unlock()
		s, _ := doFetch(d, subIdx)
		s.fuente = cola.Nombre(cola.Tarea{Dir: d})
		if n > 1 {
			s.fuente += fmt.Sprintf(" %d/%d", i+1, n)
		}
		return s
	}
	snap := fetch()
	selIdx := defaultSelIdx(snap.commits)

	if !isTTY {
		os.Stdout.WriteString(buildFrame(repoDir, snap, selIdx))
		return
	}

	restore, err := tui.EnableCBreak()
	if err == nil {
		defer restore()
	}
	tui.EnterAltScreen()
	defer tui.LeaveAltScreen()

	keys, winch, quit := tui.StartInputLoops()

	snapCh := make(chan snapshot, 2)
	refreshReq := make(chan struct{}, 1)
	go func() {
		t := time.NewTicker(5 * time.Second)
		defer t.Stop()
		for {
			select {
			case <-t.C:
			case <-refreshReq:
			}
			snapCh <- func() snapshot {
				return fetch()
			}()
		}
	}()

	clockTick := time.NewTicker(1 * time.Second)
	defer clockTick.Stop()

	draw := func() {
		if selIdx >= len(snap.commits) {
			selIdx = max(0, len(snap.commits)-1)
		}
		os.Stdout.WriteString(buildFrame(dirActual(), snap, selIdx))
	}
	draw()

	escState := 0
	for {
		select {
		case s := <-snapCh:
			oldLen := len(snap.commits)
			snap = s
			if len(snap.commits) != oldLen {
				selIdx = defaultSelIdx(snap.commits)
			}
			draw()
		case <-clockTick.C:
			draw()
		case <-winch:
			os.Stdout.WriteString("\x1b[2J")
			draw()
		case <-quit:
			return
		case k, ok := <-keys:
			if !ok || k == 'q' || k == 'Q' || k == 3 {
				return
			}
			if k == '\t' {
				nuevas := fuentes(dirActual())
				mu.Lock()
				dirs = nuevas
				dirIdx = (dirIdx + 1) % len(dirs)
				repoDir = dirs[dirIdx]
				mu.Unlock()
				snap = fetch()
				selIdx = defaultSelIdx(snap.commits)
				os.Stdout.WriteString("\x1b[2J")
				draw()
				continue
			}
			if k == 27 {
				escState = 1
				continue
			}
			if escState == 1 {
				if k == '[' {
					escState = 2
					continue
				}
				escState = 0
			} else if escState == 2 {
				escState = 0
				if (k == 'D' || k == 'A') && len(snap.commits) > 0 { // ← ↑
					selIdx = (selIdx - 1 + len(snap.commits)) % len(snap.commits)
					draw()
				} else if (k == 'C' || k == 'B') && len(snap.commits) > 0 { // → ↓
					selIdx = (selIdx + 1) % len(snap.commits)
					draw()
				}
				continue
			}

			if (k == 'h' || k == 'H' || k == 'k' || k == 'K') && len(snap.commits) > 0 {
				selIdx = (selIdx - 1 + len(snap.commits)) % len(snap.commits)
				draw()
			} else if (k == 'l' || k == 'L' || k == 'j' || k == 'J') && len(snap.commits) > 0 {
				selIdx = (selIdx + 1) % len(snap.commits)
				draw()
			} else if k == 'r' || k == 'R' {
				select {
				case refreshReq <- struct{}{}:
				default:
				}
			}
		}
	}
}
