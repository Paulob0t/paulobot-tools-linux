package cola

import "testing"

func TestNombre(t *testing.T) {
	casos := map[string]Tarea{
		"Stover":               {Dir: "/mnt/datos/Documents/wicode/Stover/Prompts/QA/cola"},
		"paulobot-tools-linux": {Dir: "/mnt/datos/Projects/paulobot-tools-linux"},
		"paulobot":             {Header: "6332a900  [bot, activa] paulobot · Cada 15 min"},
	}
	for want, tarea := range casos {
		if got := Nombre(tarea); got != want {
			t.Errorf("Nombre(%+v) = %q, quiero %q", tarea, got, want)
		}
	}
}
