#ifndef BUBBLE_H
#define BUBBLE_H

#include <stdint.h>
#include <string.h>

// Burbuja de texto pixel art. Todo se dibuja en una rejilla logica y cada
// pixel logico ocupa BUB_S x BUB_S pixeles reales, igual que el gato (2x).

typedef enum { MSG_APP = 0, MSG_TASK, MSG_HOOK, MSG_WARN, MSG_MUSIC, MSG_NOTIF, MSG_PET } MsgKind;

#define BUB_S 2
#define BUB_ADV 6       // avance por glifo (5 + 1 de separacion)
#define BUB_LINE 9      // alto de linea (8 filas + 1)
#define BUB_MAXCP 96

// Glifos 5 columnas x 8 filas: bit0 = fila de arriba, bit7 = descendente.
static const uint8_t *bub_glyph(uint32_t cp) {
    static const uint8_t sp[5] = {0, 0, 0, 0, 0};
    static const uint8_t up[26][5] = {
        {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
        {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
        {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00},
        {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40},
        {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
        {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46},
        {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
        {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63},
        {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}
    };
    static const uint8_t lo[26][5] = {
        {0x20,0x54,0x54,0x54,0x78}, {0x7F,0x48,0x44,0x44,0x38}, {0x38,0x44,0x44,0x44,0x20},
        {0x38,0x44,0x44,0x48,0x7F}, {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02},
        {0x18,0xA4,0xA4,0xA4,0x7C}, {0x7F,0x08,0x04,0x04,0x78}, {0x00,0x44,0x7D,0x40,0x00},
        {0x40,0x80,0x84,0x7D,0x00}, {0x7F,0x10,0x28,0x44,0x00}, {0x00,0x41,0x7F,0x40,0x00},
        {0x7C,0x04,0x18,0x04,0x78}, {0x7C,0x08,0x04,0x04,0x78}, {0x38,0x44,0x44,0x44,0x38},
        {0xFC,0x24,0x24,0x24,0x18}, {0x18,0x24,0x24,0x18,0xFC}, {0x7C,0x08,0x04,0x04,0x08},
        {0x48,0x54,0x54,0x54,0x20}, {0x04,0x3F,0x44,0x40,0x20}, {0x3C,0x40,0x40,0x20,0x7C},
        {0x1C,0x20,0x40,0x20,0x1C}, {0x3C,0x40,0x30,0x40,0x3C}, {0x44,0x28,0x10,0x28,0x44},
        {0x4C,0x90,0x90,0x90,0x7C}, {0x44,0x64,0x54,0x4C,0x44}
    };
    static const uint8_t num[10][5] = {
        {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, {0x42,0x61,0x51,0x49,0x46},
        {0x21,0x41,0x45,0x4B,0x31}, {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
        {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03}, {0x36,0x49,0x49,0x49,0x36},
        {0x06,0x49,0x49,0x29,0x1E}
    };
    // Acentos y signos del espanol
    static const uint8_t a_ac[5] = {0x20,0x54,0x56,0x55,0x78};
    static const uint8_t e_ac[5] = {0x38,0x54,0x56,0x55,0x18};
    static const uint8_t i_ac[5] = {0x00,0x44,0x7E,0x41,0x00};
    static const uint8_t o_ac[5] = {0x38,0x44,0x46,0x45,0x38};
    static const uint8_t u_ac[5] = {0x3C,0x40,0x42,0x21,0x7C};
    static const uint8_t u_um[5] = {0x3C,0x41,0x40,0x21,0x7C};
    static const uint8_t n_ti[5] = {0x7A,0x09,0x0B,0x0A,0x71};
    static const uint8_t N_ti[5] = {0x7C,0x0A,0x11,0x22,0x7D};
    static const uint8_t qst[5]  = {0x02,0x01,0x51,0x09,0x06};
    static const uint8_t iqs[5]  = {0x30,0x48,0x45,0x40,0x20};
    static const uint8_t exc[5]  = {0x00,0x00,0x5F,0x00,0x00};
    static const uint8_t iex[5]  = {0x00,0x00,0x7D,0x00,0x00};
    static const uint8_t dot[5]  = {0x00,0x60,0x60,0x00,0x00};
    static const uint8_t cma[5]  = {0x00,0xA0,0x60,0x00,0x00};
    static const uint8_t col[5]  = {0x00,0x36,0x36,0x00,0x00};
    static const uint8_t smc[5]  = {0x00,0xB6,0x76,0x00,0x00};
    static const uint8_t apo[5]  = {0x00,0x00,0x03,0x00,0x00};
    static const uint8_t quo[5]  = {0x00,0x03,0x00,0x03,0x00};
    static const uint8_t dsh[5]  = {0x08,0x08,0x08,0x08,0x08};
    static const uint8_t und[5]  = {0x80,0x80,0x80,0x80,0x80};
    static const uint8_t sls[5]  = {0x20,0x10,0x08,0x04,0x02};
    static const uint8_t pls[5]  = {0x08,0x08,0x3E,0x08,0x08};
    static const uint8_t pct[5]  = {0x23,0x13,0x08,0x64,0x62};
    static const uint8_t lpr[5]  = {0x00,0x1C,0x22,0x41,0x00};
    static const uint8_t rpr[5]  = {0x00,0x41,0x22,0x1C,0x00};
    static const uint8_t lbr[5]  = {0x00,0x7F,0x41,0x41,0x00};
    static const uint8_t rbr[5]  = {0x00,0x41,0x41,0x7F,0x00};
    static const uint8_t hsh[5]  = {0x14,0x7F,0x14,0x7F,0x14};
    static const uint8_t eq[5]   = {0x14,0x14,0x14,0x14,0x14};
    static const uint8_t lt[5]   = {0x08,0x14,0x22,0x41,0x00};
    static const uint8_t gt[5]   = {0x00,0x41,0x22,0x14,0x08};
    static const uint8_t ast[5]  = {0x14,0x08,0x3E,0x08,0x14};
    static const uint8_t at[5]   = {0x32,0x49,0x79,0x41,0x3E};
    static const uint8_t amp[5]  = {0x36,0x49,0x55,0x22,0x50};
    static const uint8_t til[5]  = {0x08,0x04,0x08,0x10,0x08};
    static const uint8_t ell[5]  = {0x40,0x00,0x40,0x00,0x40};
    static const uint8_t unk[5]  = {0x7F,0x41,0x41,0x41,0x7F};

    if (cp >= 'A' && cp <= 'Z') return up[cp - 'A'];
    if (cp >= 'a' && cp <= 'z') return lo[cp - 'a'];
    if (cp >= '0' && cp <= '9') return num[cp - '0'];
    switch (cp) {
        case ' ': return sp;
        case 0xE1: return a_ac; case 0xE9: return e_ac; case 0xED: return i_ac;
        case 0xF3: return o_ac; case 0xFA: return u_ac; case 0xFC: return u_um;
        case 0xF1: return n_ti; case 0xD1: return N_ti;
        case 0xC1: return up[0];  case 0xC9: return up[4]; case 0xCD: return up[8];
        case 0xD3: return up[14]; case 0xDA: return up[20]; case 0xDC: return up[20];
        case '?': return qst; case 0xBF: return iqs; case '!': return exc; case 0xA1: return iex;
        case '.': return dot; case ',': return cma; case ':': return col; case ';': return smc;
        case '\'': case 0x2019: case 0x2018: return apo;
        case '"': case 0x201C: case 0x201D: return quo;
        case '-': case 0x2013: case 0x2014: return dsh;
        case '_': return und; case '/': return sls; case '+': return pls; case '%': return pct;
        case '(': return lpr; case ')': return rpr; case '[': return lbr; case ']': return rbr;
        case '#': return hsh; case '=': return eq; case '<': return lt; case '>': return gt;
        case '*': return ast; case '@': return at; case '&': return amp; case '~': return til;
        case 0x2026: return ell;
        default: return unk;
    }
}

// Iconos 7x7, bit6 = columna izquierda.
static const uint8_t *bub_icon(MsgKind k) {
    static const uint8_t app[7]   = {0x7F,0x41,0x51,0x49,0x51,0x41,0x7F}; // ventana con >
    static const uint8_t clock[7] = {0x1C,0x2A,0x49,0x4F,0x41,0x22,0x1C};
    static const uint8_t info[7]  = {0x08,0x00,0x18,0x08,0x08,0x08,0x1C};
    static const uint8_t warn[7]  = {0x08,0x14,0x14,0x2A,0x22,0x49,0x7F};
    static const uint8_t music[7] = {0x1E,0x12,0x12,0x12,0x76,0x76,0x00};
    static const uint8_t bell[7]  = {0x08,0x1C,0x3E,0x3E,0x3E,0x7F,0x08};
    static const uint8_t heart[7] = {0x36,0x7F,0x7F,0x7F,0x3E,0x1C,0x08};
    switch (k) {
        case MSG_TASK: return clock;
        case MSG_HOOK: return info;
        case MSG_WARN: return warn;
        case MSG_MUSIC: return music;
        case MSG_NOTIF: return bell;
        case MSG_PET: return heart;
        default: return app;
    }
}

static inline uint32_t bub_utf8_next(const char **ps) {
    const unsigned char *s = (const unsigned char *)*ps;
    uint32_t cp;
    int n;
    if (s[0] < 0x80) { cp = s[0]; n = 1; }
    else if ((s[0] & 0xE0) == 0xC0 && s[1]) { cp = ((uint32_t)(s[0] & 0x1F) << 6) | (s[1] & 0x3F); n = 2; }
    else if ((s[0] & 0xF0) == 0xE0 && s[1] && s[2]) {
        cp = ((uint32_t)(s[0] & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (s[2] & 0x3F); n = 3;
    } else if ((s[0] & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) {
        cp = 0x1F000; n = 4; // emoji y demas: se descartan abajo
    } else { cp = '?'; n = 1; }
    *ps += n;
    return cp;
}

// Mezcla premultiplicada: color opaco src con alfa a (0..255) sobre dst.
static inline void bub_blend(uint32_t *d, uint32_t rgb, int a) {
    if (a <= 0) return;
    uint32_t sr = (rgb >> 16) & 0xFF, sg = (rgb >> 8) & 0xFF, sb = rgb & 0xFF;
    uint32_t da = *d >> 24, dr = (*d >> 16) & 0xFF, dg = (*d >> 8) & 0xFF, db = *d & 0xFF;
    uint32_t ia = 255 - (uint32_t)a;
    uint32_t oa = (uint32_t)a + da * ia / 255;
    uint32_t or_ = sr * (uint32_t)a / 255 + dr * ia / 255;
    uint32_t og = sg * (uint32_t)a / 255 + dg * ia / 255;
    uint32_t ob = sb * (uint32_t)a / 255 + db * ia / 255;
    *d = (oa << 24) | (or_ << 16) | (og << 8) | ob;
}

typedef struct {
    uint32_t *buf;
    int w, h;   // pixeles reales
    int fade;   // 0..255
} BubCanvas;

static inline void bub_px(BubCanvas *c, int lx, int ly, uint32_t rgb, int a) {
    a = a * c->fade / 255;
    for (int dy = 0; dy < BUB_S; dy++) {
        int y = ly * BUB_S + dy;
        if (y < 0 || y >= c->h) continue;
        for (int dx = 0; dx < BUB_S; dx++) {
            int x = lx * BUB_S + dx;
            if (x < 0 || x >= c->w) continue;
            bub_blend(&c->buf[y * c->w + x], rgb, a);
        }
    }
}

// Caja con esquinas recortadas, borde de 1 px logico.
static inline void bub_box(BubCanvas *c, int x0, int y0, int bw, int bh, uint32_t bg, uint32_t fg, int a) {
    for (int y = 0; y < bh; y++) {
        for (int x = 0; x < bw; x++) {
            int ex = (x == 0 || x == bw - 1), ey = (y == 0 || y == bh - 1);
            if (ex && ey) continue;
            bub_px(c, x0 + x, y0 + y, (ex || ey) ? fg : bg, a);
        }
    }
}

// Parte el texto en lineas cortando por palabra; '...' si no cabe.
static inline int bub_layout(const char *text, int maxc, int maxl, uint32_t lines[][BUB_MAXCP], int *lens) {
    uint32_t cps[BUB_MAXCP * 2];
    int n = 0;
    const char *p = text;
    while (*p && n < (int)(sizeof(cps) / sizeof(cps[0]))) {
        uint32_t cp = bub_utf8_next(&p);
        if (cp >= 0x1F000 || cp == 0xFE0F) continue;
        if (cp == '\t' || cp == '\n') cp = ' ';
        if (cp == ' ' && (n == 0 || cps[n - 1] == ' ')) continue;
        cps[n++] = cp;
    }
    while (n > 0 && cps[n - 1] == ' ') n--;
    int nl = 0, i = 0;
    while (i < n && nl < maxl) {
        int rest = n - i;
        int take, next;
        if (rest <= maxc) { take = rest; next = n; }
        else {
            int br = -1;
            for (int j = i + maxc; j > i; j--) if (cps[j] == ' ') { br = j; break; }
            if (br > i) { take = br - i; next = br + 1; }
            else { take = maxc; next = i + maxc; }
        }
        if (nl == maxl - 1 && next < n) {
            // ultima linea y sobra texto: cortar con elipsis
            take = rest < maxc ? rest : maxc;
            if (take > maxc - 1) take = maxc - 1;
            while (take > 0 && cps[i + take - 1] == ' ') take--;
            memcpy(lines[nl], &cps[i], (size_t)take * sizeof(uint32_t));
            lines[nl][take++] = 0x2026;
            lens[nl++] = take;
            break;
        }
        memcpy(lines[nl], &cps[i], (size_t)take * sizeof(uint32_t));
        lens[nl++] = take;
        i = next;
    }
    return nl;
}

// anchor_x/anchor_y: punta de la colita (pixeles reales de la ventana).
// lo_x/hi_x: zona visible en pantalla dentro de la ventana, para no salirse.
// age: ticks desde que aparecio (pop + maquina de escribir); left: ticks restantes (fade).
static inline void draw_bubble(uint32_t *buf, int win_w, int win_h, const char *text, MsgKind kind,
                               uint32_t accent, int anchor_x, int anchor_y, int lo_x, int hi_x,
                               int age, int left) {
    if (!text || !text[0]) return;
    const uint32_t bg = 0xFCF6F0, fg = 0x1E1E2E, shadow = 0x000000;
    uint32_t edge = fg, icol = accent;
    if (kind == MSG_WARN) { edge = 0xD9534F; icol = 0xD9534F; }

    int lw = win_w / BUB_S, lh = win_h / BUB_S;
    int ax = anchor_x / BUB_S, ay = anchor_y / BUB_S;
    int llo = lo_x > 0 ? lo_x / BUB_S : 0;
    int lhi = hi_x < win_w ? hi_x / BUB_S : lw;
    if (lhi - llo < 30) { llo = 0; lhi = lw; }

    const int pad = 3, icon_w = 7, gap = 3;
    int maxc = (lhi - llo - 2 - 2 * pad - icon_w - gap + 1) / BUB_ADV;
    if (maxc > 20) maxc = 20;
    if (maxc < 4) return;

    uint32_t lines[2][BUB_MAXCP];
    int lens[2] = {0, 0};
    int nl = bub_layout(text, maxc, 2, lines, lens);
    if (nl == 0) return;
    int maxlen = lens[0] > lens[1] ? lens[0] : lens[1];
    int has_desc = 0;
    for (int i = 0; i < lens[nl - 1]; i++) {
        uint32_t cp = lines[nl - 1][i];
        if (cp == 'g' || cp == 'j' || cp == 'p' || cp == 'q' || cp == 'y' || cp == ',' || cp == ';' || cp == '_') has_desc = 1;
    }
    int text_w = maxlen * BUB_ADV - 1;
    int text_h = (nl - 1) * BUB_LINE + (has_desc ? 8 : 7);
    int inner_h = text_h > icon_w ? text_h : icon_w;
    int bw = 2 + 2 * pad + icon_w + gap + text_w;
    int bh = 2 + 2 * pad + inner_h;

    int x0 = ax - bw / 2;
    if (x0 + bw > lhi) x0 = lhi - bw;
    if (x0 < llo) x0 = llo;
    int y0 = ay - 3 - bh;
    if (y0 < 0) y0 = 0;
    if (y0 + bh + 3 > lh) return;

    int fade = 255;
    if (left < 4) fade = left * 64;
    BubCanvas c = { buf, win_w, win_h, fade < 0 ? 0 : fade };

    // Pop: el primer tick la caja sale mas chica y sin texto.
    if (age < 1) {
        int sx = bw / 6, sy = bh / 4;
        bub_box(&c, x0 + sx, y0 + sy, bw - 2 * sx, bh - 2 * sy, bg, edge, 255);
        return;
    }

    bub_box(&c, x0 + 1, y0 + 1, bw, bh, shadow, shadow, 70);
    bub_box(&c, x0, y0, bw, bh, bg, edge, 255);

    // Colita hacia el gato
    int tx = ax;
    if (tx < x0 + 3) tx = x0 + 3;
    if (tx > x0 + bw - 4) tx = x0 + bw - 4;
    int ty = y0 + bh - 1;
    bub_px(&c, tx - 1, ty, bg, 255); bub_px(&c, tx, ty, bg, 255); bub_px(&c, tx + 1, ty, bg, 255);
    bub_px(&c, tx - 2, ty + 1, edge, 255); bub_px(&c, tx - 1, ty + 1, bg, 255);
    bub_px(&c, tx, ty + 1, bg, 255); bub_px(&c, tx + 1, ty + 1, edge, 255);
    bub_px(&c, tx - 1, ty + 2, edge, 255); bub_px(&c, tx, ty + 2, edge, 255);

    // Icono
    const uint8_t *ic = bub_icon(kind);
    int ix = x0 + 1 + pad, iy = y0 + 1 + pad + (inner_h - icon_w) / 2;
    for (int r = 0; r < 7; r++)
        for (int b = 0; b < 7; b++)
            if (ic[r] & (0x40 >> b)) bub_px(&c, ix + b, iy + r, icol, 255);

    // Texto, letra por letra (3 por tick)
    int budget = (age - 1) * 3 + 1;
    int tx0 = ix + icon_w + gap, ty0 = y0 + 1 + pad + (inner_h - text_h) / 2;
    for (int l = 0; l < nl && budget > 0; l++) {
        for (int i = 0; i < lens[l] && budget > 0; i++, budget--) {
            const uint8_t *g = bub_glyph(lines[l][i]);
            for (int cx = 0; cx < 5; cx++)
                for (int cy = 0; cy < 8; cy++)
                    if (g[cx] & (1 << cy)) bub_px(&c, tx0 + i * BUB_ADV + cx, ty0 + l * BUB_LINE + cy, fg, 255);
        }
    }
}

#endif
