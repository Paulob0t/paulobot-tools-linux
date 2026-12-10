#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN_DIR="$HOME/.local/bin"
SYSTEMD_DIR="$HOME/.config/systemd/user"
PET_DIR="$HOME/.config/pixel-pet/pets"

mkdir -p "$BIN_DIR" "$SYSTEMD_DIR" "$PET_DIR"

echo "==> Compilando pixel-tui (commits-timeline, waybar-commits, reloj-tui)..."
(cd "$ROOT/pixel-tui" && \
  go build -o "$BIN_DIR/commits-timeline" ./cmd/commits-timeline && \
  go build -o "$BIN_DIR/waybar-commits" ./cmd/waybar-commits && \
  go build -o "$BIN_DIR/reloj-tui" ./cmd/reloj-tui)

echo "==> Compilando mascota-term..."
(cd "$ROOT/mascota-term" && \
  go build -o "$BIN_DIR/mascota-term" . && \
  ln -sf "$BIN_DIR/mascota-term" "$BIN_DIR/mascota" && \
  ln -sf "$BIN_DIR/mascota-term" "$BIN_DIR/mascota-hook")

echo "==> Compilando mango-monitors..."
(cd "$ROOT/mango-monitors" && \
  go build -o "$BIN_DIR/mango-monitors" .)

echo "==> Compilando pixel-pet..."
(cd "$ROOT/pixel-pet" && make && install -m 755 pixel-pet "$BIN_DIR/pixel-pet" && rm -f pixel-pet)

echo "==> Compilando waybar-c..."
gcc -O2 -Wall -Wextra "$ROOT/waybar-c/chamba.c" -o "$BIN_DIR/chamba"
gcc -O2 -Wall -Wextra "$ROOT/waybar-c/waybar-tags.c" -o "$BIN_DIR/waybar-tags"

echo "==> Instalando scripts en $BIN_DIR..."
install -m 755 "$ROOT"/scripts/* "$BIN_DIR/"

echo "==> Copiando sprites de pixel-pet y unidades systemd..."
cp -rn "$ROOT/pixel-pet/sprites/"* "$PET_DIR/" 2>/dev/null || true
cp -n "$ROOT/systemd/"*.service "$SYSTEMD_DIR/" 2>/dev/null || true

echo "Listo. Binarios instalados en $BIN_DIR"
