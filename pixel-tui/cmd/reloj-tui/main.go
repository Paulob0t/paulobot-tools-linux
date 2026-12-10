package main

import (
	"flag"
	"fmt"
	"math"
	"os"
	"strings"
	"time"

	"pixel-tui/internal/tui"
)

// 3x5 pixel bitmap per digit (1 = filled block, 0 = space).
// Rendered either at 2x horizontal scale (6 cols wide, like tty-clock) or 1x (3 cols).
var digits = map[rune][5]string{
	'0': {"111", "101", "101", "101", "111"},
	'1': {"010", "110", "010", "010", "111"},
	'2': {"111", "001", "111", "100", "111"},
	'3': {"111", "001", "111", "001", "111"},
	'4': {"101", "101", "111", "001", "001"},
	'5': {"111", "100", "111", "001", "111"},
	'6': {"111", "100", "111", "101", "111"},
	'7': {"111", "001", "001", "001", "001"},
	'8': {"111", "101", "111", "101", "111"},
	'9': {"111", "101", "111", "001", "111"},
	':': {"0", "1", "0", "1", "0"},
	' ': {"000", "000", "000", "000", "000"},
}

var dias = [7]string{"dom", "lun", "mar", "mié", "jue", "vie", "sáb"}
var meses = [12]string{"ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic"}

// Dígitos 3x5 en medios bloques: dos filas de píxeles por línea de terminal (▀ ▄ █), así la
// hora ocupa 3 líneas en vez de 5. Cada píxel mide 2 columnas.
func renderDigits(clockStr string) []string {
	rows := make([]string, 3)
	for r := 0; r < 3; r++ {
		var b strings.Builder
		for idx, ch := range clockStr {
			if idx > 0 {
				b.WriteString("  ")
			}
			bm, ok := digits[ch]
			if !ok {
				continue
			}
			for c := range len(bm[0]) {
				arriba := bm[2*r][c] == '1'
				abajo := 2*r+1 < 5 && bm[2*r+1][c] == '1'
				switch {
				case arriba && abajo:
					b.WriteString("██")
				case arriba:
					b.WriteString("▀▀")
				case abajo:
					b.WriteString("▄▄")
				default:
					b.WriteString("  ")
				}
			}
		}
		rows[r] = b.String()
	}
	return rows
}

func formatDateES(now time.Time) string {
	return fmt.Sprintf("%s %02d %s %d", dias[now.Weekday()], now.Day(), meses[now.Month()-1], now.Year())
}

// Color RGB (truecolor) por columna: un arcoíris que se desplaza con el tiempo. Cada línea se
// adelanta un poco para que el degradado vaya en diagonal.
func arcoiris(s string, fila int, now time.Time) string {
	var b strings.Builder
	base := float64(now.UnixMilli()%12000) / 12000 * 360
	for i, ch := range []rune(s) {
		if ch == ' ' {
			b.WriteRune(ch)
			continue
		}
		r, g, bl := hsv(math.Mod(base+float64(i)*9+float64(fila)*14, 360), 0.75, 1)
		fmt.Fprintf(&b, "\x1b[1;38;2;%d;%d;%dm%c", r, g, bl, ch)
	}
	return b.String() + tui.Reset
}

func hsv(h, s, v float64) (int, int, int) {
	c := v * s
	x := c * (1 - math.Abs(math.Mod(h/60, 2)-1))
	m := v - c
	var r, g, b float64
	switch {
	case h < 60:
		r, g = c, x
	case h < 120:
		r, g = x, c
	case h < 180:
		g, b = c, x
	case h < 240:
		g, b = x, c
	case h < 300:
		r, b = x, c
	default:
		r, b = c, x
	}
	return int((r + m) * 255), int((g + m) * 255), int((b + m) * 255)
}

func centrar(s string, cols int) string {
	return strings.Repeat(" ", max(0, (cols-tui.VisibleLen(s))/2)) + s
}

func buildFrame(use12h bool) string {
	cols, lines := tui.TermSize(42, 6)
	cols = max(30, cols)
	lines = max(5, lines)

	now := time.Now()
	hora := now.Format("15:04")
	ampm := ""
	if use12h {
		hora = now.Format("3:04")
		ampm = now.Format("PM")
	}
	art := renderDigits(hora)
	// Ancho fijo de 5 glifos: la hora no brinca al pasar de 9 a 10.
	anchoFijo := tui.VisibleLen(renderDigits("00:00")[0])
	// Sin hueco del dígito que falta: la hora se centra dentro del ancho fijo.
	for r := range art {
		sobra := anchoFijo - tui.VisibleLen(art[r])
		art[r] = strings.Repeat(" ", sobra/2) + art[r] + strings.Repeat(" ", sobra-sobra/2)
	}
	// Columna lateral: AM/PM arriba y segundos abajo.
	lado := [3]string{
		tui.Cyan + fmt.Sprintf("%-3s", ampm) + tui.Reset,
		"   ",
		tui.Dim + fmt.Sprintf(":%02d", now.Second()) + tui.Reset,
	}
	// Bloque = hora + columna lateral; todo se alinea a su borde izquierdo.
	bloqueW := anchoFijo + 2 + 3
	margen := strings.Repeat(" ", max(0, (cols-bloqueW)/2))
	var body []string
	for r := range 3 {
		body = append(body, margen+arcoiris(art[r], r, now)+"  "+lado[r])
	}

	// Barra del minuto: se llena con los segundos.
	barW := min(bloqueW, cols-2)
	lleno := barW * now.Second() / 59
	barra := arcoiris(strings.Repeat("━", lleno), 1, now) +
		"\x1b[38;5;238m" + strings.Repeat("━", barW-lleno) + tui.Reset
	body = append(body, margen+barra)
	// Fecha a la izquierda y día del año a la derecha, del ancho del bloque.
	fecha := formatDateES(now)
	dia := fmt.Sprintf("día %d", now.YearDay())
	hueco := max(1, bloqueW-len([]rune(fecha))-len([]rune(dia)))
	body = append(body, margen+tui.Cyan+fecha+tui.Reset+strings.Repeat(" ", hueco)+tui.Dim+dia+tui.Reset)

	var rows []string
	// La línea sobrante va arriba: foot deja pixeles extra abajo y así se ve centrado.
	topEmpty := max(0, (lines-len(body)+1)/2)
	for range topEmpty {
		rows = append(rows, strings.Repeat(" ", cols))
	}
	for _, b := range body {
		if len(rows) < lines {
			rows = append(rows, tui.FitANSI(b, cols))
		}
	}
	for len(rows) < lines {
		rows = append(rows, strings.Repeat(" ", cols))
	}
	return "\x1b[H" + strings.Join(rows, "\n")
}

func main() {
	use12h := flag.Bool("t", true, "formato 12h (f alterna)")
	flag.Parse()

	isTTY := tui.IsTTY()
	if !isTTY {
		os.Stdout.WriteString(buildFrame(*use12h))
		return
	}

	restore, err := tui.EnableCBreak()
	if err == nil {
		defer restore()
	}
	tui.EnterAltScreen()
	defer tui.LeaveAltScreen()

	keys, winch, quit := tui.StartInputLoops()
	tick := time.NewTicker(100 * time.Millisecond)
	defer tick.Stop()

	draw := func() {
		os.Stdout.WriteString(buildFrame(*use12h))
	}
	draw()

	for {
		select {
		case <-tick.C:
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
			if k == 'f' || k == 'F' {
				*use12h = !*use12h
				draw()
			}
		}
	}
}
