CC = gcc
CFLAGS = -O2 -Wall -Wextra -pthread
LDFLAGS = -lwayland-client -lpng -pthread

SRCS = main.c wl_layer_backend.c png_loader.c xdg-shell-protocol.c wlr-layer-shell-protocol.c xdg-output-protocol.c

all: pixel-pet

pixel-pet: $(SRCS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	strip $@

install: pixel-pet
	install -m 755 pixel-pet $(HOME)/.local/bin/pixel-pet
