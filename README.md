# paulobot-tools-linux

Mini-tools personales para **Wayland**, **Waybar** y **terminal**: mascota en pantalla, mascota de terminal, reloj TUI, cola/timeline de commits y utilidades de escritorio.

## Herramientas incluidas

### 1. `pixel-tui` (Go)
Suite de utilidades TUI y módulos para Waybar:
- **`commits-timeline`**: cola/timeline interactiva en terminal para revisar y gestionar commits.
- **`waybar-commits`**: módulo para Waybar que muestra el progreso de la cola de commits.
- **`reloj-tui`**: reloj TUI con bloques de color, fecha y día del año.

| Reloj TUI (`reloj-tui`) | Waybar Commits (`waybar-commits`) |
| :---: | :---: |
| ![reloj-tui](assets/reloj-tui.png) | ![waybar-commits](assets/waybar-commits.png) |

### 2. `pixel-pet` (C + Wayland layer-shell)
Mascota pixel art flotante sobre el escritorio Wayland (`wlr-layer-shell`), con burbujas de estado/notificación, sprites configurables y servicio `systemd` de usuario (`pixel-pet.service`).

![pixel-pet](assets/pixel-pet.png)

### 3. `mascota-term` (Go)
Mascota ASCII para la terminal que reacciona al estado de agentes CLI (`claude`, `agy`), mostrando animaciones y tiempo transcurrido en una esquina de la sesión.

| Modo `agy` | Modo `claude` |
| :---: | :---: |
| ![mascota-term-agy](assets/mascota-term.png) | ![mascota-term-claude](assets/mascota-claude.png) |

<details>
<summary>Integración opcional en ~/.bashrc</summary>

```bash
claude() { if [ -n "$TMUX" ]; then command claude "$@"; else mascota-term claude "$@"; fi; }
agy()    { if [ -n "$TMUX" ]; then command agy "$@";    else mascota-term agy "$@";    fi; }
```

</details>

### 4. `mango-monitors` (Go)
Utilidad y servicios `systemd` para detectar y configurar monitores en Wayland.

### 5. `waybar-c` (C)
Binarios ligeros en C para Waybar (`chamba.c`, `waybar-tags.c`).

### 6. `scripts/` & `systemd/`
Scripts de escritorio, menús (`rofi`/`fuzzel`), capturas (`grim`/`slurp`), hooks de commits/alertas y unidades `systemd --user`.

---

## Instalación rápida

Requisitos: `go`, `gcc`, `make`, `wayland-client`, `libpng`.

```bash
git clone git@github.com:Paulob0t/paulobot-tools-linux.git
cd paulobot-tools-linux
chmod +x install.sh
./install.sh
```

Para activar la mascota en pantalla como servicio de usuario:

```bash
systemctl --user daemon-reload
systemctl --user enable --now pixel-pet.service
```
