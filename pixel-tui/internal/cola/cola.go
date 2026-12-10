// Package cola lee las tareas de `agente-bot programar --lista` y, si una tarea corre en una
// carpeta con cola.tsv (cola de commits: una entrada por bug y repo), el estado de esa cola.
package cola

import (
	"bufio"
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

// Tarea es un bloque de --lista: la línea de encabezado y la carpeta de su --dir, si la trae.
type Tarea struct {
	Header string
	Lines  []string
	Dir    string
	Activa bool
}

var dirRe = regexp.MustCompile(`--dir\s+(\S+)`)

// ParseLista separa la salida de --lista en tareas. Un encabezado lleva "[...]"; las líneas
// sangradas que le siguen son su detalle (comando y --dir).
func ParseLista(raw string) []Tarea {
	var tareas []Tarea
	for _, ln := range strings.Split(raw, "\n") {
		t := strings.TrimSpace(ln)
		if t == "" {
			continue
		}
		indent := len(ln) > 0 && (ln[0] == ' ' || ln[0] == '\t')
		if !indent && strings.Contains(t, "[") && strings.Contains(t, "]") {
			tareas = append(tareas, Tarea{Header: t, Activa: strings.Contains(t, "activa]")})
			continue
		}
		if len(tareas) == 0 {
			continue
		}
		cur := &tareas[len(tareas)-1]
		cur.Lines = append(cur.Lines, t)
		if m := dirRe.FindStringSubmatch(t); len(m) == 2 && cur.Dir == "" {
			cur.Dir = m[1]
		}
	}
	return tareas
}

// Entrada es un renglón de cola.tsv.
type Entrada struct {
	Nombre  string // 003-QA-06-back
	Bug     string // QA-06
	Repo    string // back | front
	Estado  string // pendiente | commiteado | subido | error
	Detalle string // hash corto o motivo del error
	Asunto  string // primera línea del mensaje de commit
}

// Leer devuelve las entradas de dir/cola.tsv; ok=false si la carpeta no tiene cola.
func Leer(dir string) (entradas []Entrada, ok bool) {
	if dir == "" {
		return nil, false
	}
	f, err := os.Open(filepath.Join(dir, "cola.tsv"))
	if err != nil {
		return nil, false
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		cols := strings.Split(sc.Text(), "\t")
		if len(cols) < 2 || cols[0] == "" {
			continue
		}
		e := Entrada{Nombre: cols[0], Estado: cols[1]}
		if len(cols) >= 4 {
			e.Detalle = cols[3]
		}
		// 003-QA-06-back: número, bug (puede llevar guiones) y repo al final.
		partes := strings.Split(e.Nombre, "-")
		if len(partes) >= 3 {
			e.Repo = partes[len(partes)-1]
			e.Bug = strings.Join(partes[1:len(partes)-1], "-")
		} else {
			e.Bug = e.Nombre
		}
		if b, err := os.ReadFile(filepath.Join(dir, "entradas", e.Nombre, "mensaje.txt")); err == nil {
			e.Asunto = strings.TrimSpace(strings.SplitN(string(b), "\n", 2)[0])
		}
		entradas = append(entradas, e)
	}
	return entradas, true
}

// Resumen cuenta subidas, total y la primera entrada en error (nil si no hay).
func Resumen(entradas []Entrada) (subidas, total int, err *Entrada) {
	for i := range entradas {
		switch entradas[i].Estado {
		case "subido":
			subidas++
		case "error":
			if err == nil {
				err = &entradas[i]
			}
		}
	}
	return subidas, len(entradas), err
}

var etiquetaRe = regexp.MustCompile(`\]\s+(\S+)\s+·`)

// Nombre identifica la tarea en la barra. Orden: archivo .nombre en su carpeta, la carpeta de
// proyecto que la contiene (primer nivel bajo Projects o Documents/wicode) y, si no, la
// etiqueta de la tarea en --lista.
func Nombre(t Tarea) string {
	if t.Dir != "" {
		if b, err := os.ReadFile(filepath.Join(t.Dir, ".nombre")); err == nil {
			if n := strings.TrimSpace(string(b)); n != "" {
				return n
			}
		}
		partes := strings.Split(filepath.Clean(t.Dir), string(filepath.Separator))
		for i := 0; i+1 < len(partes); i++ {
			p := strings.ToLower(partes[i])
			if p == "projects" || (p == "wicode" && i > 0 && strings.ToLower(partes[i-1]) == "documents") {
				return partes[i+1]
			}
		}
	}
	if m := etiquetaRe.FindStringSubmatch(t.Header); len(m) == 2 {
		return m[1]
	}
	return "tarea"
}
