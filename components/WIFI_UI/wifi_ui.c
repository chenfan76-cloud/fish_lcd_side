/**
 * ============================================================
 * 文件名  : wifi_ui.c
 * 功  能  : 240x240 LCD 开机 WiFi 配网界面与内置 ISO/IEC 18004
 *           QR Code Version 2-L (25x25) 编码绘制实现
 * ============================================================
 */
#include "wifi_ui.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "lcd.h"

#define QR_SIZE         25      /* Version 2: 21 + 4*(2-1) = 25 */
#define QR_DATA_CW      34      /* Version 2-L 数据码字数 */
#define QR_EC_CW        10      /* Version 2-L 纠错码字数 */
#define QR_TOTAL_CW     (QR_DATA_CW + QR_EC_CW)

/* ---------- 极简 5x7 ASCII 位图字库（仅覆盖配网提示用到的字符） ---------- */
typedef struct {
    char ch;
    uint8_t col[5];
} glyph5x7_t;

static const glyph5x7_t k_font5x7[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00}},
    {'.', {0x00, 0x60, 0x60, 0x00, 0x00}},
    {':', {0x00, 0x36, 0x36, 0x00, 0x00}},
    {'/', {0x20, 0x10, 0x08, 0x04, 0x02}},
    {'_', {0x40, 0x40, 0x40, 0x40, 0x40}},
    {'-', {0x08, 0x08, 0x08, 0x08, 0x08}},
    {'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}},
    {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}},
    {'2', {0x42, 0x61, 0x51, 0x49, 0x46}},
    {'3', {0x21, 0x41, 0x45, 0x4B, 0x31}},
    {'4', {0x18, 0x14, 0x12, 0x7F, 0x10}},
    {'5', {0x27, 0x45, 0x45, 0x45, 0x39}},
    {'6', {0x3C, 0x4A, 0x49, 0x49, 0x30}},
    {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
    {'8', {0x36, 0x49, 0x49, 0x49, 0x36}},
    {'9', {0x06, 0x49, 0x49, 0x29, 0x1E}},
    {'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}},
    {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
    {'C', {0x3E, 0x41, 0x41, 0x41, 0x22}},
    {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
    {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}},
    {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
    {'G', {0x3E, 0x41, 0x49, 0x49, 0x7A}},
    {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}},
    {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}},
    {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
    {'N', {0x7F, 0x04, 0x08, 0x10, 0x7F}},
    {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}},
    {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
    {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
    {'S', {0x46, 0x49, 0x49, 0x49, 0x31}},
    {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}},
    {'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}},
    {'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}},
    {'h', {0x7F, 0x08, 0x04, 0x04, 0x78}},
    {'t', {0x04, 0x3F, 0x44, 0x40, 0x20}},
    {'p', {0x7C, 0x14, 0x14, 0x14, 0x08}},
    {'a', {0x20, 0x54, 0x54, 0x54, 0x78}},
    {'c', {0x38, 0x44, 0x44, 0x44, 0x20}},
    {'e', {0x38, 0x54, 0x54, 0x54, 0x18}},
    {'g', {0x0C, 0x52, 0x52, 0x52, 0x3E}},
    {'i', {0x00, 0x44, 0x7D, 0x40, 0x00}},
    {'n', {0x7C, 0x08, 0x04, 0x04, 0x78}},
    {'o', {0x38, 0x44, 0x44, 0x44, 0x38}},
    {'r', {0x7C, 0x08, 0x04, 0x04, 0x08}},
    {'s', {0x48, 0x54, 0x54, 0x54, 0x20}},
    {'w', {0x3C, 0x40, 0x30, 0x40, 0x3C}},
};

static const uint8_t *find_glyph(char ch)
{
    size_t n = sizeof(k_font5x7) / sizeof(k_font5x7[0]);
    for (size_t i = 0; i < n; i++) {
        if (k_font5x7[i].ch == ch) {
            return k_font5x7[i].col;
        }
    }
    return k_font5x7[0].col;
}

static void fill_rect(uint16_t *fb, int x, int y, int w, int h, uint16_t color)
{
    for (int py = y; py < y + h; py++) {
        if (py < 0 || py >= LCD_HEIGHT) continue;
        uint16_t *row = fb + py * LCD_WIDTH;
        for (int px = x; px < x + w; px++) {
            if (px < 0 || px >= LCD_WIDTH) continue;
            row[px] = color;
        }
    }
}

static void draw_text_centered(uint16_t *fb, int y, const char *str, int scale, uint16_t color)
{
    int len = (int)strlen(str);
    int char_w = 6 * scale;
    int total_w = len * char_w - scale;
    int x = (LCD_WIDTH - total_w) / 2;

    for (int i = 0; i < len; i++) {
        const uint8_t *col = find_glyph(str[i]);
        for (int c = 0; c < 5; c++) {
            uint8_t bits = col[c];
            for (int r = 0; r < 7; r++) {
                if (bits & (1u << r)) {
                    fill_rect(fb, x + c * scale, y + r * scale, scale, scale, color);
                }
            }
        }
        x += char_w;
    }
}

/* ---------- GF(256) 与 Reed-Solomon 纠错码（QR Version 2-L） ---------- */
static uint8_t gf_mul(uint8_t a, uint8_t b)
{
    uint8_t r = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1) r ^= a;
        uint8_t hi = a & 0x80;
        a <<= 1;
        if (hi) a ^= 0x1D; /* primitive poly 0x11D */
        b >>= 1;
    }
    return r;
}

static void rs_encode_10(const uint8_t *data, int data_len, uint8_t *ec_out)
{
    /* 生成多项式：prod_{i=0}^{9}(x - 2^i) */
    uint8_t gen[QR_EC_CW + 1];
    memset(gen, 0, sizeof(gen));
    gen[0] = 1;
    uint8_t alpha = 1;
    for (int i = 0; i < QR_EC_CW; i++) {
        for (int j = i + 1; j > 0; j--) {
            gen[j] = gen[j - 1] ^ gf_mul(gen[j], alpha);
        }
        gen[0] = gf_mul(gen[0], alpha);
        alpha = gf_mul(alpha, 2);
    }

    uint8_t rem[QR_EC_CW];
    memset(rem, 0, sizeof(rem));
    for (int i = 0; i < data_len; i++) {
        uint8_t factor = data[i] ^ rem[0];
        memmove(rem, rem + 1, QR_EC_CW - 1);
        rem[QR_EC_CW - 1] = 0;
        for (int j = 0; j < QR_EC_CW; j++) {
            rem[j] ^= gf_mul(gen[QR_EC_CW - 1 - j], factor);
        }
    }
    memcpy(ec_out, rem, QR_EC_CW);
}

static void set_mod(uint8_t mat[QR_SIZE][QR_SIZE], bool res[QR_SIZE][QR_SIZE], int r, int c, bool dark)
{
    if (r >= 0 && r < QR_SIZE && c >= 0 && c < QR_SIZE) {
        mat[r][c] = dark ? 1 : 0;
        res[r][c] = true;
    }
}

static void place_finder(uint8_t mat[QR_SIZE][QR_SIZE], bool res[QR_SIZE][QR_SIZE], int r0, int c0)
{
    for (int r = -1; r <= 7; r++) {
        for (int c = -1; c <= 7; c++) {
            bool in7 = (r >= 0 && r <= 6 && c >= 0 && c <= 6);
            bool dark = false;
            if (in7) {
                bool border = (r == 0 || r == 6 || c == 0 || c == 6);
                bool center = (r >= 2 && r <= 4 && c >= 2 && c <= 4);
                dark = border || center;
            }
            set_mod(mat, res, r0 + r, c0 + c, dark);
        }
    }
}

static void place_alignment(uint8_t mat[QR_SIZE][QR_SIZE], bool res[QR_SIZE][QR_SIZE], int cr, int cc)
{
    for (int dr = -2; dr <= 2; dr++) {
        for (int dc = -2; dc <= 2; dc++) {
            bool border = (dr == -2 || dr == 2 || dc == -2 || dc == 2);
            bool dark = border || (dr == 0 && dc == 0);
            set_mod(mat, res, cr + dr, cc + dc, dark);
        }
    }
}

static void qr_encode_v2_l(const char *text, uint8_t mat[QR_SIZE][QR_SIZE])
{
    bool res[QR_SIZE][QR_SIZE];
    memset(mat, 0, QR_SIZE * QR_SIZE);
    memset(res, 0, sizeof(res));

    /* 1. 构造 Byte 模式数据流（最多 32 字节） */
    int len = (int)strlen(text);
    if (len > 32) len = 32;

    uint8_t cw[QR_TOTAL_CW];
    memset(cw, 0, sizeof(cw));

    int bit_pos = 0;
    /* 4-bit mode: 0100 (Byte) */
    cw[0] = 0x40;
    bit_pos = 4;
    /* 8-bit length */
    cw[0] |= (uint8_t)((len >> 4) & 0x0F);
    cw[1] = (uint8_t)((len & 0x0F) << 4);
    bit_pos = 12;

    for (int i = 0; i < len; i++) {
        uint8_t b = (uint8_t)text[i];
        int byte_i = bit_pos / 8;
        int bit_off = bit_pos % 8;
        cw[byte_i] |= (uint8_t)(b >> bit_off);
        if (bit_off > 0) {
            cw[byte_i + 1] |= (uint8_t)(b << (8 - bit_off));
        }
        bit_pos += 8;
    }

    /* 结束符（4 bits 0）并字节对齐后按 0xEC / 0x11 交替填充 */
    bit_pos += 4;
    int next_byte = (bit_pos + 7) / 8;
    static const uint8_t k_pad[2] = {0xEC, 0x11};
    for (int i = next_byte, p = 0; i < QR_DATA_CW; i++, p ^= 1) {
        cw[i] = k_pad[p];
    }

    /* 2. 计算 10 字节 Reed-Solomon 纠错码字 */
    rs_encode_10(cw, QR_DATA_CW, cw + QR_DATA_CW);

    /* 3. 功能图形：定位符、校正符、时序线、暗模块、格式信息占位 */
    place_finder(mat, res, 0, 0);
    place_finder(mat, res, 0, QR_SIZE - 7);
    place_finder(mat, res, QR_SIZE - 7, 0);
    place_alignment(mat, res, 18, 18);

    for (int i = 8; i < QR_SIZE - 8; i++) {
        set_mod(mat, res, 6, i, (i % 2) == 0);
        set_mod(mat, res, i, 6, (i % 2) == 0);
    }
    set_mod(mat, res, 17, 8, true); /* 固定暗模块 (4*V+9, 8) */

    /* 预留格式信息区（ECC-L + Mask 0 格式位） */
    for (int i = 0; i < 9; i++) {
        if (!res[8][i]) res[8][i] = true;
        if (!res[i][8]) res[i][8] = true;
    }
    for (int i = 0; i < 8; i++) {
        if (!res[8][QR_SIZE - 1 - i]) res[8][QR_SIZE - 1 - i] = true;
        if (!res[QR_SIZE - 1 - i][8]) res[QR_SIZE - 1 - i][8] = true;
    }

    /* 4. 之字形放置数据与纠错比特，并应用 Mask 0: (r + c) % 2 == 0 */
    int total_bits = QR_TOTAL_CW * 8;
    int bi = 0;
    int dir = -1;
    int r = QR_SIZE - 1;
    for (int c = QR_SIZE - 1; c > 0; c -= 2) {
        if (c == 6) c--;
        while (r >= 0 && r < QR_SIZE) {
            for (int dc = 0; dc < 2; dc++) {
                int cc = c - dc;
                if (!res[r][cc]) {
                    bool dark = false;
                    if (bi < total_bits) {
                        dark = ((cw[bi / 8] >> (7 - (bi % 8))) & 1) != 0;
                        bi++;
                    }
                    if (((r + cc) % 2) == 0) {
                        dark = !dark;
                    }
                    mat[r][cc] = dark ? 1 : 0;
                }
            }
            r += dir;
        }
        dir = -dir;
        r += dir;
    }

    /* 5. 写入格式信息：ECC Level L (01) + Mask 0 (000) => BCH+XOR = 0x77C4 */
    const uint16_t fmt = 0x77C4;
    for (int i = 0; i < 15; i++) {
        bool bit = ((fmt >> i) & 1) != 0;
        if (i < 6) {
            mat[i][8] = bit;
        } else if (i < 8) {
            mat[i + 1][8] = bit;
        } else {
            mat[QR_SIZE - 15 + i][8] = bit;
        }

        if (i < 8) {
            mat[8][QR_SIZE - 1 - i] = bit;
        } else if (i < 9) {
            mat[8][15 - i] = bit;
        } else {
            mat[8][14 - i] = bit;
        }
    }
}

void wifi_ui_render(uint16_t *fb, const char *ap_ssid, const char *config_url, int connecting)
{
    /* 深海渐变背景 */
    for (int y = 0; y < LCD_HEIGHT; y++) {
        uint8_t r = (uint8_t)(4 + (y * 6) / LCD_HEIGHT);
        uint8_t g = (uint8_t)(18 + (y * 16) / LCD_HEIGHT);
        uint8_t b = (uint8_t)(38 + (y * 28) / LCD_HEIGHT);
        uint16_t c = lcd_rgb565(r, g, b);
        uint16_t *row = fb + y * LCD_WIDTH;
        for (int x = 0; x < LCD_WIDTH; x++) {
            row[x] = c;
        }
    }

    uint16_t title_c = lcd_rgb565(125, 226, 255);
    uint16_t text_c  = lcd_rgb565(220, 240, 255);
    uint16_t sub_c   = lcd_rgb565(155, 200, 228);

    if (connecting) {
        draw_text_centered(fb, 18, "CONNECTING", 2, title_c);
    } else {
        draw_text_centered(fb, 18, "WIFI SETUP", 2, title_c);
    }

    /* 绘制居中的二维码白底框（25*4 = 100px + 四周 12px 静区 = 124px） */
    uint8_t qr[QR_SIZE][QR_SIZE];
    qr_encode_v2_l(config_url, qr);

    const int mod_px = 4;
    const int quiet = 12;
    const int box_sz = QR_SIZE * mod_px + quiet * 2;
    const int box_x = (LCD_WIDTH - box_sz) / 2;
    const int box_y = 46;

    fill_rect(fb, box_x, box_y, box_sz, box_sz, lcd_rgb565(255, 255, 255));
    for (int r = 0; r < QR_SIZE; r++) {
        for (int c = 0; c < QR_SIZE; c++) {
            if (qr[r][c]) {
                fill_rect(fb,
                          box_x + quiet + c * mod_px,
                          box_y + quiet + r * mod_px,
                          mod_px, mod_px,
                          lcd_rgb565(0, 0, 0));
            }
        }
    }

    /* 底部提示：热点名与配网地址 */
    draw_text_centered(fb, 184, "AP:", 1, sub_c);
    draw_text_centered(fb, 198, ap_ssid, 2, text_c);
    draw_text_centered(fb, 220, config_url, 1, title_c);
}
