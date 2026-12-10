package main

// Escenas: gato (izquierda, 11 columnas) + objeto de la actividad (derecha,
// 18 columnas), 6 líneas. En los objetos, "{texto........}" (16 caracteres
// entre llaves) se reemplaza por el archivo/comando real, y "{codigo........}"
// por una línea de código que se va "tecleando".

import (
	"strings"
	"unicode/utf8"
)

// Poses del gato. Cada una: 6 líneas.
var poses = map[string][]string{
	"sentado": {
		``,
		`   /\_/\`,
		`  ( o.o )`,
		`  /  ^  \`,
		` ( |   | )`,
		` (_|___|_)~`,
	},
	"tecleando": {
		``,
		`   /\_/\`,
		`  ( >.< )`,
		`  /  w  \__`,
		` ( |   |  =`,
		` (_|___|_)~`,
	},
	"tecleando2": {
		``,
		`   /\_/\`,
		`  ( >.< )`,
		`  /  w  \_`,
		` ( |   | =`,
		` (_|___|_) ~`,
	},
	"atento": {
		``,
		`   /\_/\`,
		`  ( o_o )`,
		`  /  -  \__`,
		` ( |   |  =`,
		` (_|___|_)~`,
	},
	"leyendo": {
		``,
		`   /\_/\`,
		`  ( o.o )`,
		`  /  >  \__`,
		` ( |   |   `,
		` (_|___|_)~`,
	},
	"parpadeo": {
		``,
		`   /\_/\`,
		`  ( -.o )`,
		`  /  >  \__`,
		` ( |   |   `,
		` (_|___|_) ~`,
	},
	"durmiendo": {
		``,
		``,
		``,
		`   /\_/\  ___`,
		`  ( -.- )(   )~`,
		` (__)(__)'---'`,
	},
	"durmiendo2": {
		``,
		``,
		``,
		`   /\_/\  ___`,
		`  ( -.- )(   ) ~`,
		` (__)(__)'---'`,
	},
	"pensando": {
		``,
		`   /\_/\`,
		`  ( o.O )`,
		`  / ~   \`,
		` ( |  /|)`,
		` (_|___|_)~`,
	},
	"sorpresa": {
		``,
		`   /\_/\`,
		`  ( O.O )`,
		`  /  o  \`,
		` ( |   | )`,
		` (_|___|_) ~`,
	},
	"feliz": {
		``,
		` \ /\_/\ /`,
		`  ( ^.^ )`,
		`  \  v  /`,
		`   |   |`,
		`  (_|_|_)~`,
	},
	"feliz2": {
		``,
		`   /\_/\`,
		`  ( ^.^ )`,
		` \/  v  \/`,
		`   |   |`,
		`  (_|_|_) ~`,
	},
}

// Objetos: 6 líneas cada frame.
var props = map[estado][][]string{
	idle: {
		{``, `   z`, `      Z`, ``, ``, ``},
		{``, `      z`, `   Z`, ``, ``, ``},
	},
	pensando: {
		{`   .-----------.`, `  (  ?  ...    )`, `   '-----------'`, `  o`, ` .`, ``},
		{`   .-----------.`, `  (  ...  ?    )`, `   '-----------'`, `  o`, ` .`, ``},
	},
	editando: {
		{`.----------------.`, `|{texto.........}|`, `|{codigo........}|`, `'------.  .------'`, `  [__][__][__]`, ``},
		{`.----------------.`, `|{texto.........}|`, `|{codigo........}|`, `'------.  .------'`, `  [__][##][__]`, ``},
	},
	escribiendo: {
		{`  ______________`, ` | NUEVO        |`, ` |{texto.......}|`, ` | ~~~~~~~ ~~   |`, ` |_______  ~~ _/`, `          \__/ `},
		{`  ______________`, ` | NUEVO        |`, ` |{texto.......}|`, ` | ~~~~~~~ ~~~~ |`, ` |____~~~  ~~ _/`, `          \__/ `},
	},
	leyendo: {
		{`  _______ _______`, ` |{texto}|~~~~~~ |`, ` | ~~~~~ |~~~~~  |`, ` | ~~~~  |~~~~~~ |`, ` |_______|_______|`, ``},
		{`  _______ _______`, ` |{texto}|~~~~~~ |`, ` | ~~~~~ |~~~~   |`, ` | ~~~~  |~~~~~~ |`, ` |_______|_______|`, ``},
	},
	bash: {
		{`.----------------.`, `|{texto.........}|`, `| _              |`, `'------.  .------'`, `  [__][__][__]`, ``},
		{`.----------------.`, `|{texto.........}|`, `| >> ...         |`, `'------.  .------'`, `  [__][__][__]`, ``},
	},
	git: {
		{`.----------------.`, `|{texto.........}|`, `| * --o--o       |`, `|      \         |`, `'----------------'`, ``},
		{`.----------------.`, `|{texto.........}|`, `| * --o--o--o    |`, `|      \--o      |`, `'----------------'`, ``},
	},
	probando: {
		{`.----------------.`, `|{texto.........}|`, `| PASS ok        |`, `| RUN  ...       |`, `'----------------'`, ``},
		{`.----------------.`, `|{texto.........}|`, `| PASS ok        |`, `| PASS ok        |`, `'----------------'`, ``},
	},
	compilando: {
		{`.----------------.`, `|{texto.........}|`, `| [###        ]  |`, `| compilando...  |`, `'----------------'`, ``},
		{`.----------------.`, `|{texto.........}|`, `| [#######    ]  |`, `| compilando...  |`, `'----------------'`, ``},
		{`.----------------.`, `|{texto.........}|`, `| [###########]  |`, `| compilando...  |`, `'----------------'`, ``},
	},
	instalando: {
		{`.----------------.`, `|{texto.........}|`, `| bajando  [##  ]|`, `'----------------'`, `   ___  ___`, `  |pkg||pkg|`},
		{`.----------------.`, `|{texto.........}|`, `| bajando  [####]|`, `'----------------'`, `   ___  ___  ___`, `  |pkg||pkg||pkg|`},
	},
	buscando: {
		{`  ~~~ ~~~~ ~~~`, `  ~~ {texto.....}`, `  ~~~~ ~~ ~~~~`, `       ___`, `  ----(   )`, `        ~~~`},
		{`  ~~~ ~~~~ ~~~`, `  ~~ {texto.....}`, `  ~~~~ ~~ ~~~~`, `         ___`, `  ------(   )`, `          ~~~`},
	},
	web: {
		{`.----------------.`, `|o o o  internet |`, `|{texto.........}|`, `|  (@)  ~~~~~~   |`, `'----------------'`, ``},
		{`.----------------.`, `|o o o  internet |`, `|{texto.........}|`, `|  (@)  ~~~~ ~~  |`, `'----------------'`, ``},
	},
	ayudante: {
		{``, `       /\_/\`, `  ->  ( o.o )`, `      {texto...}`, `       (_|_|_)`, ``},
		{``, `       /\_/\`, `  ~>  ( ^.^ )`, `      {texto...}`, `       (_|_|_)`, ``},
	},
	pregunta: {
		{`  .------------.`, ` (  ¿te puedo   )`, ` (  preguntar?  )`, `  '--.---------'`, `    '`, ``},
		{`  .------------.`, ` (  ¡responde   )`, ` (   abajo!  ?  )`, `  '--.---------'`, `    '`, ``},
	},
	listo: {
		{`  *    .    *`, ` .----------.`, ` | ✓ LISTO  |`, ` '----------'`, `   *   .   *`, ``},
		{`    .  *  .`, ` .----------.`, ` | ✓ LISTO  |`, ` '----------'`, `  .  *   *  .`, ``},
	},
}

// Pose del gato por estado (frames alternados).
var posePorEstado = map[estado][]string{
	idle:        {"durmiendo", "durmiendo2"},
	pensando:    {"pensando", "sentado"},
	editando:    {"tecleando", "tecleando2"},
	escribiendo: {"tecleando", "tecleando2"},
	leyendo:     {"leyendo", "parpadeo"},
	bash:        {"atento", "tecleando"},
	git:         {"atento", "tecleando2"},
	probando:    {"atento", "sorpresa"},
	compilando:  {"atento", "atento"},
	instalando:  {"atento", "sentado"},
	buscando:    {"leyendo", "parpadeo"},
	web:         {"atento", "parpadeo"},
	ayudante:    {"sentado", "feliz"},
	pregunta:    {"sorpresa", "sentado"},
	listo:       {"feliz", "feliz2"},
}

// Código que se va tecleando en la pantalla al programar.
var codigo = []string{"func arreglar(", "if err != nil {", "  return x", "}", "for _, v := range"}

func ajustar(s string, n int) string {
	r := []rune(s)
	if len(r) > n {
		return string(r[:n-1]) + "…"
	}
	return s + strings.Repeat(" ", n-len(r))
}

// rellenar reemplaza {texto...} y {codigo...} manteniendo el ancho del hueco.
func rellenar(linea, texto, cod string) string {
	for _, marca := range []struct{ ini, val string }{{"{texto", texto}, {"{codigo", cod}} {
		i := strings.Index(linea, marca.ini)
		if i < 0 {
			continue
		}
		j := strings.Index(linea[i:], "}")
		if j < 0 {
			continue
		}
		ancho := j + 1
		linea = linea[:i] + ajustar(marca.val, ancho) + linea[i+j+1:]
	}
	return linea
}

func escena(est estado, frame int, texto string) string {
	ps := posePorEstado[est]
	pose := poses[ps[frame%len(ps)]]
	pf := props[est]
	prop := pf[frame%len(pf)]
	// Código tecleándose: crece de a poco y cambia de línea.
	c := codigo[(frame/12)%len(codigo)]
	n := frame%12 + 1
	if n > utf8.RuneCountInString(c) {
		n = utf8.RuneCountInString(c)
	}
	cod := " " + string([]rune(c)[:n]) + "_"
	var out []string
	for i := 0; i < 6; i++ {
		izq := pose[i]
		if k := utf8.RuneCountInString(izq); k < 12 {
			izq += strings.Repeat(" ", 12-k)
		}
		out = append(out, strings.TrimRight(izq+rellenar(prop[i], " "+texto, cod), " "))
	}
	return strings.Join(out, "\n")
}
