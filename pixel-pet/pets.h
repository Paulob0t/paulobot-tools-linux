#ifndef PETS_H
#define PETS_H

#include <stdint.h>

#define SPRITE_W 20
#define SPRITE_H 16

typedef struct {
    const char *name;
    // Paleta por carácter:
    // K=contorno, 1=principal, 2=secundario/panza/cara, 3=oreja/acento,
    // L=ojo izq, R=ojo der, C=chapita, Z=zzz
    uint32_t c_k, c_1, c_2, c_3, c_l, c_r, c_c, c_z;
    // 0=solido, 1=rayas cabeza/cola, 2=tuxedo, 3=siames
    int pattern;
} PetTheme;

static inline uint32_t rgb_px(uint8_t r, uint8_t g, uint8_t b) {
    return (0xFFu << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static const PetTheme PET_THEMES[] = {
    {
        .name = "blanco",
        .c_k = 0xFF1E1E2E, .c_1 = 0xFFFFFFFF, .c_2 = 0xFFFFFFFF, .c_3 = 0xFFF5E0DC,
        .c_l = 0xFF64D2FF, .c_r = 0xFF64D2FF, .c_c = 0xFFFFC8DD, .c_z = 0xFFF9E2AF,
        .pattern = 0
    },
    {
        .name = "naranja",
        .c_k = 0xFF1E1E2E, .c_1 = 0xFFF5A94C, .c_2 = 0xFFD97D28, .c_3 = 0xFFD97D28,
        .c_l = 0xFF1E1E2E, .c_r = 0xFF1E1E2E, .c_c = 0xFFF5A94C, .c_z = 0xFFF9E2AF,
        .pattern = 1
    },
    {
        .name = "gris",
        .c_k = 0xFF1E1E2E, .c_1 = 0xFFC5C9D3, .c_2 = 0xFF8C92A0, .c_3 = 0xFFE6E8EE,
        .c_l = 0xFF1E1E2E, .c_r = 0xFF1E1E2E, .c_c = 0xFFC5C9D3, .c_z = 0xFFF9E2AF,
        .pattern = 1
    },
    {
        .name = "cafe",
        .c_k = 0xFF1E1E2E, .c_1 = 0xFF8E7B68, .c_2 = 0xFF5C4B3B, .c_3 = 0xFF5C4B3B,
        .c_l = 0xFF1E1E2E, .c_r = 0xFF1E1E2E, .c_c = 0xFF8E7B68, .c_z = 0xFFF9E2AF,
        .pattern = 1
    },
    {
        .name = "negro",
        .c_k = 0xFF0B0B12, .c_1 = 0xFF1E1E28, .c_2 = 0xFF2D2D3B, .c_3 = 0xFF2D2D3B,
        .c_l = 0xFFF5A623, .c_r = 0xFFF5A623, .c_c = 0xFF1E1E28, .c_z = 0xFFF9E2AF,
        .pattern = 0
    },
    {
        .name = "tuxedo",
        .c_k = 0xFF1E1E2E, .c_1 = 0xFF555966, .c_2 = 0xFFFFFFFF, .c_3 = 0xFF3E424D,
        .c_l = 0xFF1E1E2E, .c_r = 0xFF1E1E2E, .c_c = 0xFFFFFFFF, .c_z = 0xFFF9E2AF,
        .pattern = 2
    },
    {
        .name = "siames",
        .c_k = 0xFF1E1E2E, .c_1 = 0xFFF5EDE0, .c_2 = 0xFF5A4636, .c_3 = 0xFF423225,
        .c_l = 0xFF52C8F5, .c_r = 0xFF52C8F5, .c_c = 0xFF5A4636, .c_z = 0xFFF9E2AF,
        .pattern = 3
    },
    {
        .name = "hetero",
        .c_k = 0xFF1E1E2E, .c_1 = 0xFFFFFFFF, .c_2 = 0xFF1E1E28, .c_3 = 0xFFFFFFFF,
        .c_l = 0xFF52C8F5, .c_r = 0xFFF9D423, .c_c = 0xFFFFFFFF, .c_z = 0xFFF9E2AF,
        .pattern = 2
    }
};

#define PET_COUNT ((int)(sizeof(PET_THEMES) / sizeof(PET_THEMES[0])))

// Siluetas base 20x16 estilo chibi de la referencia:
// '1'=cuerpo, '2'=detalle/panza/rayas, 'L'=ojo izq, 'R'=ojo der, 'N'=nariz, 'C'=chapita, 'T'=cola
static const char *WALK_FRAMES[2][SPRITE_H] = {
    {
        "..KK....KK..........",
        ".K11K..K11K.........",
        ".K11KKKK11K.........",
        "K1111221111K........",
        "K1111111111K........",
        "K1L11NN11R1K........",
        "K1C111111C1K........",
        ".KKKKKKKKKK.........",
        ".K11111111K......KK.",
        ".K11111111K.....KTTK",
        ".K11111111K....KTTK.",
        ".K11111111K...KTTK..",
        ".K11KKKK11K..KTTK...",
        ".K11K..K11K.KKTK....",
        ".KKKK..KKKKKKK......",
        "...................."
    },
    {
        "..KK....KK..........",
        ".K11K..K11K.........",
        ".K11KKKK11K.........",
        "K1111221111K........",
        "K1111111111K........",
        "K1L11NN11R1K........",
        "K1C111111C1K........",
        ".KKKKKKKKKK.........",
        ".K11111111K.........",
        ".K11111111K....KK...",
        ".K11111111K...KTTK..",
        ".K11111111K..KTTK...",
        ".K11KKKK11K.KTTK....",
        "..K11K..K11KKTK.....",
        "..KKKK..KKKKKK......",
        "...................."
    }
};

static const char *SIT_FRAMES[2][SPRITE_H] = {
    {
        "..KK....KK..........",
        ".K11K..K11K.........",
        ".K11KKKK11K.........",
        "K1111221111K........",
        "K1111111111K........",
        "K1L11NN11R1K........",
        "K1C111111C1K........",
        ".KKKKKKKKKK.........",
        ".K11111111K......KK.",
        ".K11111111K.....KTTK",
        ".K11111111K....KTTK.",
        ".K11111111K...KTTK..",
        ".K11KKKK11K..KTTK...",
        ".K11K..K11K.KKTK....",
        ".KKKK..KKKKKKK......",
        "...................."
    },
    {
        // Parpadeo
        "..KK....KK..........",
        ".K11K..K11K.........",
        ".K11KKKK11K.........",
        "K1111221111K........",
        "K1111111111K........",
        "K1K11NN11K1K........",
        "K1C111111C1K........",
        ".KKKKKKKKKK.........",
        ".K11111111K.........",
        ".K11111111K.....KK..",
        ".K11111111K....KTTK.",
        ".K11111111K...KTTK..",
        ".K11KKKK11K..KTTK...",
        ".K11K..K11K.KKTK....",
        ".KKKK..KKKKKKK......",
        "...................."
    }
};

static const char *SLEEP_FRAMES[2][SPRITE_H] = {
    {
        ".............ZZZ....",
        "..............Z.....",
        ".............ZZZ....",
        "....................",
        ".........ZZ.........",
        "..........Z.........",
        "..KK....KK..........",
        ".K11K..K11K.........",
        ".K11KKKK11K.........",
        "K1111221111KK.......",
        "K1K11NN11K111KK.....",
        "K1C111111C11111K....",
        ".K1111111111111K....",
        ".K1111111111111K....",
        "..KKKKKKKKKKKKK.....",
        "...................."
    },
    {
        "....................",
        "..............ZZZ...",
        "...............Z....",
        "..............ZZZ...",
        "....................",
        "..........ZZ........",
        "..KK....KK..........",
        ".K11K..K11K.........",
        ".K11KKKK11K.........",
        "K1111221111KK.......",
        "K1K11NN11K111KK.....",
        "K1C111111C11111K....",
        ".K1111111111111K....",
        ".K1111111111111K....",
        "..KKKKKKKKKKKKK.....",
        "...................."
    }
};

static inline uint32_t theme_pixel(const PetTheme *t, char ch, int x, int y) {
    switch (ch) {
        case 'K': return t->c_k;
        case 'N': return t->c_k;
        case 'L': return t->c_l;
        case 'R': return t->c_r;
        case 'C': return t->c_c;
        case 'Z': return t->c_z;
        case 'T':
            if (t->pattern == 1 && ((x + y) % 2 == 0)) return t->c_2;
            if (t->pattern == 3) return t->c_2;
            if (t->pattern == 2 && y >= 11) return t->c_2;
            return t->c_1;
        case '2':
            if (t->pattern == 0) return t->c_1;
            if (t->pattern == 2) return t->c_1;
            if (t->pattern == 3) return t->c_2;
            return t->c_2;
        case '1':
            if (t->pattern == 1) {
                if ((y == 4 || y == 5) && (x == 1 || x == 10)) return t->c_2;
                if (y == 9 && (x >= 4 && x <= 7)) return t->c_2;
            } else if (t->pattern == 2) {
                if (y >= 6) return t->c_2;
            } else if (t->pattern == 3) {
                if (y == 5 || y == 6) return t->c_2;
                if (y == 1) return t->c_3;
            }
            return t->c_1;
        default:
            return 0x00000000u;
    }
}

#endif
