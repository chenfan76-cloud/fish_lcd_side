/**
 * ============================================================
 * 文件名  : fish_anim.c
 * 功  能  : 240x240 侧视线条鱼缸动画引擎
 * 场  景  : 1. 上浅下深的柔和深海背景渐变 + 顶部微动水波线；
 *           2. 底部柔和起伏的沙壤底床（双层沙丘曲线 + 散落沙粒）；
 *           3. 5 丛植根于沙壤中的线条水草，随水波行波柔顺左右摇晃；
 *           4. 两条侧视抗锯齿线条小鱼：红色小鱼（青蓝色小鱼已改为红色配色）
 *              与暖橙小鱼，均含背鳍/腹鳍/胸鳍/叉尾/鳃线/圆眼；
 *           5. 一条侧视 3D 抗锯齿线条蝠鲼，带饱满双线头鳍、缓慢上下扇翼、
 *              尾基小背鳍、双线渐细长鞭尾与不定时 360° 翻身；
 *           6. 从水草间缓缓升起并左右飘动的气泡轮廓。
 * ============================================================
 */
#include "fish_anim.h"
#include "lcd.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_heap_caps.h"

#define NUM_FISH        3   /* 侧视小鱼数量（0=红鱼, 1=橙鱼, 2=小丑鱼） */
#define NUM_BUBBLES     10  /* 上升气泡数量 */
#define NUM_PLANKTON    10  /* 漂浮微粒（浮游物）数量 */
#define NUM_PLANTS      15  /* 水草叶片总数（分布为 5 丛） */
#define PLANT_SEGS      9   /* 每株水草的分段采样数 */
#define NUM_SAND_DOTS   36  /* 沙壤表面散落细沙粒数量 */
#define FISH_SEGS       9   /* 立体小鱼脊柱采样段数（用于先转身再甩尾） */
#define RAY_TAIL_PTS    12  /* 蝠鲼长鞭尾分段数 */
#define JELLY_TENTACLES 5   /* 透明水母触手数量 */
#define JELLY_TENT_SEGS 8   /* 每根触手分段数 */

/* ==================== 游动速度与动态参数集中配置 ==================== */
#define FISH0_BASE_SPEED     40.0f /* 红色小鱼基础水平游速（像素/秒） */
#define FISH1_BASE_SPEED     46.0f /* 暖橙小鱼基础水平游速（像素/秒） */
#define CLOWN_BASE_SPEED     36.0f /* 小丑鱼基础水平游速（像素/秒） */
#define FISH_TAIL_SPEED      5.4f  /* 小鱼摆尾频率（弧度/秒） */
#define MANTA_BASE_SPEED     24.0f /* 蝠鲼基础水平滑翔速度（像素/秒） */
#define MANTA_FLAP_SPEED     2.0f  /* 蝠鲼波浪扇翼频率（弧度/秒） */
#define JELLY_PULSE_SPEED    2.5f  /* 水母伞盖伸缩脉冲频率（弧度/秒） */
#define SEAWEED_SWAY_SPEED   1.45f /* 水草随波摇晃频率（弧度/秒） */
/* ================================================================== */

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

/** 3D 立体侧视小鱼状态结构体 */
typedef struct {
    float x;            /* 鱼体中心 X 坐标 */
    float y;            /* 鱼体中心 Y 坐标 */
    float vx;           /* 水平速度（正=向右游，负=向左游） */
    float target_dir;   /* 目标水平方向：+1.0 向右，-1.0 向左 */
    float yaw;          /* 鱼头 3D 偏航角：0=向右, PI/2=正对镜头, PI=向左 */
    float seg_yaw[FISH_SEGS]; /* 各节脊柱延迟偏航角，实现“先转身再甩尾” */
    float base_speed;   /* 基础水平游速（像素/秒） */
    float length;       /* 鱼身长度（像素） */
    float height;       /* 鱼身半高（像素） */
    float thickness;    /* 鱼身半厚（像素，立体圆润度） */
    float phase;        /* 摆尾与上下轻浮相位 */
    float bob_y;        /* 基准巡游高度 */
    float bob_timer;    /* 下次调整游动高度的倒计时 */
    float pitch;        /* 俯仰角（弧度） */
    bool is_clownfish;  /* 是否为小丑鱼（绘制三道黑边白纹与圆润黑边鳍） */
    uint8_t body_r, body_g, body_b;
    uint8_t fin_r, fin_g, fin_b;
} fish_side_t;

/** 透明伸缩水母状态结构体 */
typedef struct {
    float x;            /* 伞盖中心 X 坐标 */
    float y;            /* 伞盖中心 Y 坐标 */
    float vx;           /* 水平漂移速度 */
    float vy;           /* 垂直推进/沉降速度 */
    float tilt;         /* 伞盖轻微倾斜角（弧度） */
    float target_tilt;  /* 目标倾斜角 */
    float wander_timer; /* 切换漂移方向倒计时 */
    float phase;        /* 伸缩脉冲相位（0 -> 2*PI） */
    uint8_t bell_r, bell_g, bell_b;     /* 伞盖主发光色 */
    uint8_t inner_r, inner_g, inner_b;  /* 内核/口腕发光色 */
} jellyfish_t;

/** 侧视 3D 线条蝠鲼状态结构体 */
typedef struct {
    float x;            /* 身体中心 X 坐标 */
    float y;            /* 身体中心 Y 坐标 */
    float vx;           /* 水平速度 */
    float target_dir;   /* 目标方向：+1.0 向右，-1.0 向左 */
    float yaw;          /* 真实 3D 偏航角：0=向右, PI/2=正对镜头, PI=向左 */
    float base_speed;   /* 基础巡游速度 */
    float pitch;        /* 俯仰姿态角（随上下游动缓慢抬头/低头） */
    float target_y;     /* 目标巡游水层高度 */
    float y_timer;      /* 下次切换水层的倒计时 */
    float wing_span;    /* 半翼展（像素） */
    float tail_len;     /* 长鞭尾长度（像素） */
    float phase;        /* 缓慢扇翼相位 */
    bool rolling;       /* 是否正在执行 360° 翻身 */
    float roll_progress;/* 翻身进度 0.0 -> 1.0 */
    float roll_duration;/* 单次翻身耗时（秒） */
    float roll_dir;     /* 翻身方向 */
    float roll_angle;   /* 当前翻滚角（弧度） */
    float roll_cooldown;/* 下次翻身倒计时（秒） */
    uint8_t dorsal_r, dorsal_g, dorsal_b;
    uint8_t ventral_r, ventral_g, ventral_b;
    uint8_t detail_r, detail_g, detail_b;
} manta_side_t;

/** 单株水草状态结构体 */
typedef struct {
    float root_x;       /* 根部 X 坐标 */
    float root_y;       /* 根部 Y 坐标（贴合沙壤曲线） */
    float height;       /* 叶片高度（像素） */
    float width;        /* 叶片基部半宽（用于双线嫩叶，0 表示单细叶） */
    float phase;        /* 摇晃相位偏移 */
    float sway_amp;     /* 摇晃幅度（像素） */
    float lean;         /* 固有微倾偏移 */
    uint8_t r, g, b;    /* 叶片颜色 */
    float alpha;        /* 透明度（区分前后景层次） */
} plant_blade_t;

/** 沙壤细沙粒结构体 */
typedef struct {
    int x;
    int y;
    uint8_t r, g, b;
    float alpha;
} sand_dot_t;

/** 上升气泡结构体 */
typedef struct {
    float x;
    float y;
    float vy;
    float sway_phase;
    int radius;
} bubble_t;

typedef struct {
    float x, y;         /* 中心坐标 */
    float vx;           /* 当前水平速度（像素/秒） */
    float facing;       /* 朝向：+1.0f=向右, -1.0f=向左 */
    float base_speed;   /* 基础水平游速（像素/秒） */
    float bob_y;        /* 目标漂浮基准高度 */
    float bob_timer;    /* 切换高度计时器 */
    float bob_phase;    /* 上下沉浮正弦相位 */
    float fin_phase;    /* 背鳍高频扇动相位 */
    float tail_phase;   /* 卷尾轻微摆动相位 */
} seahorse_t;

typedef struct {
    float x, y;         /* 浮游微粒位置 */
    float vx, vy;       /* 缓慢斜向漂流速度 */
    float phase;        /* 微弱闪烁相位 */
} plankton_t;

static uint16_t s_bg_lut[LCD_HEIGHT]; /* 预计算的 240 行水体垂直渐变色表 */
static uint16_t *s_static_bg = NULL;   /* 预烘焙静态底图（水色渐变 + 丁达尔光束 + 礁石 + 沙壤） */
static fish_side_t s_fish[NUM_FISH];
static seahorse_t s_seahorse;
static manta_side_t s_ray;
static jellyfish_t s_jelly;
static plant_blade_t s_plants[NUM_PLANTS];
static sand_dot_t s_sand_dots[NUM_SAND_DOTS];
static bubble_t s_bubbles[NUM_BUBBLES];
static plankton_t s_plankton[NUM_PLANKTON];
static float s_time = 0.0f;
static bool s_show_clock = true;     /* 背景时钟显示开关（由 main.c 控制） */
static int s_clock_font = 0;         /* 时钟字体样式：0=圆润无衬线, 1=古典衬线, 2=微圆点阵, 3=细线七段 */
static float s_clock_sec = 12.0f * 3600.0f; /* 内部计时起点：默认从 12:00 开始走时 */
static int s_layer_order[5] = { 3, 0, 1, 2, 4 }; /* 图层绘制顺序：0/1/2=三条鱼, 3=蝠鲼, 4=水母 */
static bool s_pair_overlap[10] = { false };      /* 5 个生物两两之间上一帧是否重叠 */

static float rand_range(float min_val, float max_val)
{
    return min_val + ((float)rand() / (float)RAND_MAX) * (max_val - min_val);
}

/** 计算给定 X 坐标处的沙壤底床主轮廓 Y 坐标 */
static float sand_surface_y(float x)
{
    return 208.0f
         + 5.5f * sinf(x * 0.028f + 0.6f)
         + 2.8f * sinf(x * 0.068f + 1.9f);
}

/** 带边界裁剪的 Alpha 混合像素绘制（呈现细腻抗锯齿发光线条） */
static inline void blend_pixel(uint16_t *fb, int x, int y,
                               uint8_t r, uint8_t g, uint8_t b, float alpha)
{
    if ((unsigned)x >= LCD_WIDTH || (unsigned)y >= LCD_HEIGHT || alpha <= 0.01f) {
        return;
    }
    if (alpha > 1.0f) {
        alpha = 1.0f;
    }
    uint16_t raw = fb[y * LCD_WIDTH + x];
    uint16_t c = (uint16_t)((raw << 8) | (raw >> 8));
    uint8_t br = (uint8_t)(((c >> 11) & 0x1F) << 3);
    uint8_t bg = (uint8_t)(((c >> 5) & 0x3F) << 2);
    uint8_t bb = (uint8_t)((c & 0x1F) << 3);

    uint8_t nr = (uint8_t)(br + (r - br) * alpha);
    uint8_t ng = (uint8_t)(bg + (g - bg) * alpha);
    uint8_t nb = (uint8_t)(bb + (b - bb) * alpha);
    fb[y * LCD_WIDTH + x] = lcd_rgb565(nr, ng, nb);
}

/** Xiaolin Wu 抗锯齿浮点直线绘制 */
static void draw_aa_line(uint16_t *fb, float x0, float y0, float x1, float y1,
                         uint8_t r, uint8_t g, uint8_t b, float alpha)
{
    bool steep = fabsf(y1 - y0) > fabsf(x1 - x0);
    if (steep) {
        float t;
        t = x0; x0 = y0; y0 = t;
        t = x1; x1 = y1; y1 = t;
    }
    if (x0 > x1) {
        float t;
        t = x0; x0 = x1; x1 = t;
        t = y0; y0 = y1; y1 = t;
    }

    float dx = x1 - x0;
    float dy = y1 - y0;
    float grad = (fabsf(dx) < 0.0001f) ? 1.0f : (dy / dx);

    float xend = roundf(x0);
    float yend = y0 + grad * (xend - x0);
    float xgap = 1.0f - (x0 + 0.5f - floorf(x0 + 0.5f));
    int xpxl1 = (int)xend;
    int ypxl1 = (int)floorf(yend);
    float fpart = yend - floorf(yend);
    if (steep) {
        blend_pixel(fb, ypxl1, xpxl1, r, g, b, (1.0f - fpart) * xgap * alpha);
        blend_pixel(fb, ypxl1 + 1, xpxl1, r, g, b, fpart * xgap * alpha);
    } else {
        blend_pixel(fb, xpxl1, ypxl1, r, g, b, (1.0f - fpart) * xgap * alpha);
        blend_pixel(fb, xpxl1, ypxl1 + 1, r, g, b, fpart * xgap * alpha);
    }
    float intery = yend + grad;

    xend = roundf(x1);
    yend = y1 + grad * (xend - x1);
    xgap = (x1 + 0.5f - floorf(x1 + 0.5f));
    int xpxl2 = (int)xend;
    int ypxl2 = (int)floorf(yend);
    fpart = yend - floorf(yend);
    if (steep) {
        blend_pixel(fb, ypxl2, xpxl2, r, g, b, (1.0f - fpart) * xgap * alpha);
        blend_pixel(fb, ypxl2 + 1, xpxl2, r, g, b, fpart * xgap * alpha);
    } else {
        blend_pixel(fb, xpxl2, ypxl2, r, g, b, (1.0f - fpart) * xgap * alpha);
        blend_pixel(fb, xpxl2, ypxl2 + 1, r, g, b, fpart * xgap * alpha);
    }

    for (int x = xpxl1 + 1; x < xpxl2; x++) {
        int ip = (int)floorf(intery);
        float fp = intery - (float)ip;
        if (steep) {
            blend_pixel(fb, ip, x, r, g, b, (1.0f - fp) * alpha);
            blend_pixel(fb, ip + 1, x, r, g, b, fp * alpha);
        } else {
            blend_pixel(fb, x, ip, r, g, b, (1.0f - fp) * alpha);
            blend_pixel(fb, x, ip + 1, r, g, b, fp * alpha);
        }
        intery += grad;
    }
}

/** 带边界裁剪的不透明单像素写入（用于实心图层遮挡填充） */
static inline void put_pixel_solid(uint16_t *fb, int x, int y, uint16_t color)
{
    if ((unsigned)x < LCD_WIDTH && (unsigned)y < LCD_HEIGHT) {
        fb[y * LCD_WIDTH + x] = color;
    }
}

/** 扫描线实心三角形填充（100% 不透明，确保上层鱼完全遮挡下层鱼） */
static void fill_tri_solid(uint16_t *fb,
                           float x0, float y0,
                           float x1, float y1,
                           float x2, float y2,
                           uint16_t color)
{
    /* 按 Y 坐标升序排列顶点 y0 <= y1 <= y2 */
    float tx, ty;
    if (y0 > y1) { tx = x0; x0 = x1; x1 = tx; ty = y0; y0 = y1; y1 = ty; }
    if (y1 > y2) { tx = x1; x1 = x2; x2 = tx; ty = y1; y1 = y2; y2 = ty; }
    if (y0 > y1) { tx = x0; x0 = x1; x1 = tx; ty = y0; y0 = y1; y1 = ty; }

    float total_h = y2 - y0;
    if (total_h < 0.5f) {
        return;
    }

    int iy0 = (int)ceilf(y0);
    int iy2 = (int)floorf(y2);
    if (iy0 < 0) iy0 = 0;
    if (iy2 >= LCD_HEIGHT) iy2 = LCD_HEIGHT - 1;

    for (int y = iy0; y <= iy2; y++) {
        float yf = (float)y;
        bool second_half = (yf > y1) || (y1 == y0);
        float seg_h = second_half ? (y2 - y1) : (y1 - y0);
        if (seg_h < 0.001f) seg_h = 0.001f;

        float alpha = (yf - y0) / total_h;
        float beta = second_half ? ((yf - y1) / seg_h) : ((yf - y0) / seg_h);

        float ax = x0 + (x2 - x0) * alpha;
        float bx = second_half ? (x1 + (x2 - x1) * beta) : (x0 + (x1 - x0) * beta);
        if (ax > bx) {
            float tmp = ax; ax = bx; bx = tmp;
        }
        int ix0 = (int)floorf(ax);
        int ix1 = (int)ceilf(bx);
        if (ix0 < 0) ix0 = 0;
        if (ix1 >= LCD_WIDTH) ix1 = LCD_WIDTH - 1;
        uint16_t *row = fb + y * LCD_WIDTH;
        for (int x = ix0; x <= ix1; x++) {
            row[x] = color;
        }
    }
}

/** 扫描线实心四边形填充（拆分为两个三角形） */
static void fill_quad_solid(uint16_t *fb,
                            float x0, float y0,
                            float x1, float y1,
                            float x2, float y2,
                            float x3, float y3,
                            uint16_t color)
{
    fill_tri_solid(fb, x0, y0, x1, y1, x2, y2, color);
    fill_tri_solid(fb, x0, y0, x2, y2, x3, y3, color);
}

/** 抗锯齿细小圆环（用于气泡与鱼眼） */
static void draw_circle_aa(uint16_t *fb, int cx, int cy, int r,
                           uint8_t cr, uint8_t cg, uint8_t cb, float alpha)
{
    int x = r;
    int y = 0;
    int err = 1 - x;
    while (x >= y) {
        blend_pixel(fb, cx + x, cy + y, cr, cg, cb, alpha);
        blend_pixel(fb, cx + y, cy + x, cr, cg, cb, alpha);
        blend_pixel(fb, cx - y, cy + x, cr, cg, cb, alpha);
        blend_pixel(fb, cx - x, cy + y, cr, cg, cb, alpha);
        blend_pixel(fb, cx - x, cy - y, cr, cg, cb, alpha);
        blend_pixel(fb, cx - y, cy - x, cr, cg, cb, alpha);
        blend_pixel(fb, cx + y, cy - x, cr, cg, cb, alpha);
        blend_pixel(fb, cx + x, cy - y, cr, cg, cb, alpha);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

/** 用预烘焙静态底图或渐变色表快速填充 240x240 背景 */
static void clear_water_bg(uint16_t *fb)
{
    if (s_static_bg != NULL) {
        memcpy(fb, s_static_bg, (size_t)LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t));
        return;
    }
    for (int y = 0; y < LCD_HEIGHT; y++) {
        uint16_t c = s_bg_lut[y];
        uint32_t packed = ((uint32_t)c << 16) | c;
        uint32_t *row32 = (uint32_t *)(fb + y * LCD_WIDTH);
        for (int x = 0; x < LCD_WIDTH / 2; x++) {
            row32[x] = packed;
        }
    }
}

/** 绘制顶部微动水面波纹线 */
static void draw_water_surface(uint16_t *fb)
{
    const int steps = 24;
    float px = 0.0f, py = 0.0f;
    for (int i = 0; i <= steps; i++) {
        float x = (float)i * ((float)(LCD_WIDTH - 1) / (float)steps);
        float y = 10.0f + 2.2f * sinf(x * 0.06f + s_time * 1.4f)
                        + 1.1f * sinf(x * 0.13f - s_time * 2.1f);
        if (i > 0) {
            draw_aa_line(fb, px, py, x, y, 125, 211, 252, 0.38f);
        }
        px = x;
        py = y;
    }
}

/** 绘制底部沙壤底床（双层柔和沙丘线条 + 散落细沙粒） */
static void draw_sandbed(uint16_t *fb)
{
    /* 1. 轻度填充沙壤底层色调，营造明显的侧视地面感 */
    for (int x = 0; x < LCD_WIDTH; x++) {
        int sy = (int)lroundf(sand_surface_y((float)x));
        if (sy < 0) sy = 0;
        for (int y = sy; y < LCD_HEIGHT; y++) {
            float depth = (float)(y - sy) / 36.0f;
            if (depth > 1.0f) depth = 1.0f;
            uint8_t sr = (uint8_t)(42 - depth * 18);
            uint8_t sg = (uint8_t)(38 - depth * 16);
            uint8_t sb = (uint8_t)(30 - depth * 10);
            fb[y * LCD_WIDTH + x] = lcd_rgb565(sr, sg, sb);
        }
    }

    /* 2. 主沙丘抗锯齿轮廓线与次层沙波纹理线 */
    const int steps = 30;
    float p0x = 0.0f, p0y = 0.0f;
    float p1x = 0.0f, p1y = 0.0f;
    for (int i = 0; i <= steps; i++) {
        float x = (float)i * ((float)(LCD_WIDTH - 1) / (float)steps);
        float y0 = sand_surface_y(x);
        float y1 = y0 + 9.0f + 2.2f * sinf(x * 0.055f + 2.4f);
        if (i > 0) {
            draw_aa_line(fb, p0x, p0y, x, y0, 214, 185, 138, 0.78f);
            draw_aa_line(fb, p1x, p1y, x, y1, 168, 140, 102, 0.34f);
        }
        p0x = x; p0y = y0;
        p1x = x; p1y = y1;
    }

    /* 3. 散落在沙壤上的细沙粒与小卵石点 */
    for (int i = 0; i < NUM_SAND_DOTS; i++) {
        const sand_dot_t *d = &s_sand_dots[i];
        blend_pixel(fb, d->x, d->y, d->r, d->g, d->b, d->alpha);
        if ((i % 5) == 0) {
            blend_pixel(fb, d->x + 1, d->y, d->r, d->g, d->b, d->alpha * 0.6f);
        }
    }
}

/** 绘制随水波柔顺摇晃的多丛水草（bg_layer=true 绘制中景后层草丛，false 绘制最前景草丛） */
static void draw_seaweed(uint16_t *fb, bool bg_layer)
{
    for (int p = 0; p < NUM_PLANTS; p++) {
        bool is_bg = (p >= 6 && p <= 8); /* 丛 3 放在鱼群后方营造景深 */
        if (is_bg != bg_layer) {
            continue;
        }
        const plant_blade_t *pl = &s_plants[p];
        float a_scale = is_bg ? 0.65f : 1.0f;
        float px_l = 0.0f, py_l = 0.0f;
        float px_r = 0.0f, py_r = 0.0f;

        for (int i = 0; i <= PLANT_SEGS; i++) {
            float t = (float)i / (float)PLANT_SEGS;
            /* 水波行波：越靠近叶尖摇晃幅度越大（t^1.6），根部固定在沙壤里 */
            float wave = sinf(s_time * SEAWEED_SWAY_SPEED + pl->phase - t * 2.15f);
            float sway = (wave * pl->sway_amp + pl->lean) * powf(t, 1.55f);
            float cx = pl->root_x + sway;
            float cy = pl->root_y - t * pl->height;

            if (pl->width > 0.2f) {
                /* 双线宽叶水草：中下部略宽，叶尖收拢成尖角 */
                float hw = pl->width * sinf(M_PI * (0.20f + 0.78f * t));
                float lx = cx - hw;
                float rx = cx + hw;
                if (i > 0) {
                    draw_aa_line(fb, px_l, py_l, lx, cy, pl->r, pl->g, pl->b, pl->alpha * a_scale);
                    draw_aa_line(fb, px_r, py_r, rx, cy, pl->r, pl->g, pl->b, pl->alpha * 0.85f * a_scale);
                }
                px_l = lx; py_l = cy;
                px_r = rx; py_r = cy;
            } else {
                /* 细叶水草：柔和单线摇曳 */
                if (i > 0) {
                    draw_aa_line(fb, px_l, py_l, cx, cy, pl->r, pl->g, pl->b, pl->alpha * a_scale);
                }
                px_l = cx; py_l = cy;
            }
        }
    }
}

/** 将 3D 鱼身局部点 (wx, wy, wz) 按鱼头正朝向和俯仰投影到屏幕（+wz 朝向观众） */
static void fish_proj(float cx, float cy, float pitch, float dx, float dy, float dz, float *ox, float *oy)
{
    float persp = 150.0f / (150.0f - dz);
    float cp = cosf(pitch);
    float sp = sinf(pitch);
    float rx = dx * cp - dy * sp;
    float ry = dx * sp + dy * cp;
    *ox = cx + rx * persp;
    *oy = cy + ry * persp;
}

/** 颜色按亮度系数缩放（用于顶部受光高光 / 底部阴影明暗过渡） */
static inline uint8_t shade_ch(uint8_t c, float mul)
{
    float v = (float)c * mul;
    if (v < 0.0f) v = 0.0f;
    if (v > 255.0f) v = 255.0f;
    return (uint8_t)v;
}

/** 颜色通道线性插值（用于鱼体背部向淡白色肚皮的自然过渡） */
static inline uint8_t lerp_ch(uint8_t a, uint8_t b, float t)
{
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return (uint8_t)((float)a + ((float)b - (float)a) * t);
}

/** 更新 3D 立体小鱼游动状态与“先转头身、后甩尾”延迟脊柱链 */
static void update_fish_side(fish_side_t *f, float dt)
{
    float max_y = sand_surface_y(f->x) - f->height - 2.0f;

    f->bob_timer -= dt;
    if (f->bob_timer <= 0.0f) {
        f->bob_y = rand_range(40.0f, max_y - 3.0f);
        f->bob_timer = rand_range(2.8f, 5.5f);
    }

    /* 靠近左右屏幕边界时触发面向观众的 180° 掉头（0 <-> PI，经过 PI/2 正面视角） */
    if (f->x < 40.0f) {
        f->target_dir = 1.0f;
    } else if (f->x > (LCD_WIDTH - 40.0f)) {
        f->target_dir = -1.0f;
    }

    float target_yaw = (f->target_dir > 0.0f) ? 0.0f : M_PI;
    float yaw_err = target_yaw - f->yaw;
    /* 头部先快速转向（限速保持正面鱼头鱼嘴的插帧过程清晰可见） */
    float turn_step = yaw_err * 3.8f;
    if (turn_step > 3.1f) turn_step = 3.1f;
    if (turn_step < -3.1f) turn_step = -3.1f;
    f->yaw += turn_step * dt;
    if (f->yaw < 0.0f) f->yaw = 0.0f;
    if (f->yaw > M_PI) f->yaw = M_PI;

    /* 脊柱分段延迟追随：头部先转，身体中段随后，尾巴最后甩过来 */
    f->seg_yaw[0] += (f->yaw - f->seg_yaw[0]) * (dt * 12.0f);
    for (int i = 1; i < FISH_SEGS; i++) {
        float follow_rate = 9.0f - (float)i * 0.45f;
        f->seg_yaw[i] += (f->seg_yaw[i - 1] - f->seg_yaw[i]) * (dt * follow_rate);
    }

    /* 转身经过正面（sin(yaw) 较大）时自然放缓水平移动，突出正面停留感 */
    float forward_factor = fabsf(cosf(f->yaw));
    float desired_vx = cosf(f->yaw) * f->base_speed * (0.35f + 0.65f * forward_factor);
    f->vx += (desired_vx - f->vx) * (dt * 3.8f);

    float vy = (f->bob_y - f->y) * 0.80f + sinf(f->phase * 0.55f) * 7.5f;
    f->x += f->vx * dt;
    f->y += vy * dt;

    if (f->x < 22.0f) f->x = 22.0f;
    if (f->x > LCD_WIDTH - 22.0f) f->x = LCD_WIDTH - 22.0f;
    if (f->y < 30.0f) f->y = 30.0f;
    /* 最下不超过当前 X 处沙壤顶层线条（保留鱼腹半高 + 2px 间隙） */
    max_y = sand_surface_y(f->x) - f->height - 2.0f;
    if (f->y > max_y) f->y = max_y;

    /* 根据垂直/水平速度计算轻微俯仰角（正对镜头时自动回正） */
    float target_pitch = atan2f(vy, fabsf(f->vx) + 18.0f) * 0.45f * cosf(f->yaw);
    f->pitch += (target_pitch - f->pitch) * (dt * 4.5f);

    f->phase += FISH_TAIL_SPEED * dt;
    if (f->phase > 2.0f * M_PI) {
        f->phase -= 2.0f * M_PI;
    }
}

/**
 * @brief 绘制带明暗体积感、3D 轮廓线与正面头嘴插帧的立体小鱼
 * @note  1. 沿 9 段延迟脊柱重建 3D 椭球身体（头部先转，尾部滞后甩动）；
 *        2. 上背高光、侧腹中间调、下腹暗部阴影形成柔和立体明暗；
 *        3. 转身经过 yaw≈PI/2 时自动呈现圆润正面鱼头、对称双眼、O 形鱼嘴与双胸鳍。
 */
static void draw_fish_side(uint16_t *fb, const fish_side_t *f)
{
    float seg_len = f->length / (float)(FISH_SEGS - 1);

    /* 1. 由鱼体中心向前/向后积分 9 段 3D 脊柱坐标（带延迟甩尾） */
    float sx[FISH_SEGS], sy[FISH_SEGS], sz[FISH_SEGS];
    float mid_i = (float)(FISH_SEGS - 1) * 0.5f;
    int anchor = (int)mid_i;
    sx[anchor] = 0.0f;
    sy[anchor] = 0.0f;
    sz[anchor] = 0.0f;

    for (int i = anchor - 1; i >= 0; i--) {
        float yw = f->seg_yaw[i];
        float wag = sinf(f->phase - (float)i * 0.55f) * 0.35f;
        float nx = -sinf(yw);
        float nz = cosf(yw);
        sx[i] = sx[i + 1] + cosf(yw) * seg_len + nx * wag;
        sz[i] = sz[i + 1] + sinf(yw) * seg_len + nz * wag;
        sy[i] = 0.0f;
    }
    for (int i = anchor + 1; i < FISH_SEGS; i++) {
        float yw = f->seg_yaw[i];
        float t = (float)i / (float)(FISH_SEGS - 1);
        float wag = sinf(f->phase - t * 3.4f) * (t * t) * 2.2f;
        float nx = -sinf(yw);
        float nz = cosf(yw);
        sx[i] = sx[i - 1] - cosf(yw) * seg_len + nx * wag;
        sz[i] = sz[i - 1] - sinf(yw) * seg_len + nz * wag;
        sy[i] = 0.0f;
    }

    /* 2. 计算各站位背/腹/侧轮廓半径，并填充柔和明暗阴影层（顶部受光、底部背光） */
    float top_x[FISH_SEGS], top_y[FISH_SEGS];
    float bot_x[FISH_SEGS], bot_y[FISH_SEGS];
    float up_x[FISH_SEGS],  up_y[FISH_SEGS];
    float mid_x[FISH_SEGS], mid_y[FISH_SEGS];
    float lo_x[FISH_SEGS],  lo_y[FISH_SEGS];
    float hh[FISH_SEGS], hw[FISH_SEGS];

    for (int i = 0; i < FISH_SEGS; i++) {
        float t = (float)i / (float)(FISH_SEGS - 1);
        float profile = sinf(M_PI * powf(t, 0.70f));
        if (i == 0) profile = 0.34f; /* 吻端留出圆润嘴部截面，正面看更可爱 */
        if (i == FISH_SEGS - 1) profile = 0.16f;
        hh[i] = f->height * profile;
        hw[i] = f->thickness * profile;

        float yw = f->seg_yaw[i];
        /* 侧向水平法线（指向朝观众的那一侧身体表面） */
        float lx = -sinf(yw);
        float lz = cosf(yw);
        if (lz < 0.0f) { lx = -lx; lz = -lz; }

        /* 垂直阴影填充线：在每个截面用 5 条渐明渐暗的微透明斜线填充出饱满体积感 */
        float px_prev = 0.0f, py_prev = 0.0f;
        for (int b = 0; b <= 6; b++) {
            float bf = (float)b / 6.0f; /* 0=顶部背光高光 -> 1=底部阴影 */
            float ang = -M_PI * 0.5f + M_PI * bf;
            float vy = sinf(ang) * hh[i];
            float vw = cosf(ang) * hw[i];
            float px, py;
            fish_proj(f->x, f->y, f->pitch,
                      sx[i] + lx * vw, sy[i] + vy, sz[i] + lz * vw, &px, &py);
            if (b > 0) {
                /* 背部呈本色受光，下腹自然过渡到柔和的淡银白色鱼肚 */
                float belly_t = (bf > 0.45f) ? ((bf - 0.45f) / 0.55f) : 0.0f;
                float light = 1.12f - bf * 0.28f;
                uint8_t sr = lerp_ch(shade_ch(f->body_r, light), 228, belly_t * 0.72f);
                uint8_t sg = lerp_ch(shade_ch(f->body_g, light), 234, belly_t * 0.72f);
                uint8_t sb = lerp_ch(shade_ch(f->body_b, light), 240, belly_t * 0.72f);
                draw_aa_line(fb, px_prev, py_prev, px, py, sr, sg, sb, 0.34f);
            }
            px_prev = px;
            py_prev = py;
        }

        /* 采样 5 条立体纬线：背脊、上高光带、侧中线、下暗带、腹线 */
        fish_proj(f->x, f->y, f->pitch, sx[i], sy[i] - hh[i], sz[i], &top_x[i], &top_y[i]);
        fish_proj(f->x, f->y, f->pitch, sx[i], sy[i] + hh[i] * 0.88f, sz[i], &bot_x[i], &bot_y[i]);
        fish_proj(f->x, f->y, f->pitch,
                  sx[i] + lx * (hw[i] * 0.72f), sy[i] - hh[i] * 0.50f, sz[i] + lz * (hw[i] * 0.72f),
                  &up_x[i], &up_y[i]);
        fish_proj(f->x, f->y, f->pitch,
                  sx[i] + lx * hw[i], sy[i], sz[i] + lz * hw[i],
                  &mid_x[i], &mid_y[i]);
        fish_proj(f->x, f->y, f->pitch,
                  sx[i] + lx * (hw[i] * 0.72f), sy[i] + hh[i] * 0.48f, sz[i] + lz * (hw[i] * 0.72f),
                  &lo_x[i], &lo_y[i]);
    }

    /* 3. 先做 100% 不透明明暗实心遮挡层填充（背部本色 → 侧腹过渡 → 柔和淡白色鱼肚；小丑鱼带三条黑边白纹） */
    for (int i = 0; i < FISH_SEGS - 1; i++) {
        bool white_band = f->is_clownfish && (i == 1 || i == 4 || i == 6);
        uint16_t c_top, c_mid_hi, c_mid_lo, c_bot;
        if (white_band) {
            c_top    = lcd_rgb565(242, 246, 250);
            c_mid_hi = lcd_rgb565(234, 240, 245);
            c_mid_lo = lcd_rgb565(214, 222, 230);
            c_bot    = lcd_rgb565(188, 198, 208);
        } else if (f->is_clownfish) {
            c_top    = lcd_rgb565(255, 138, 12);
            c_mid_hi = lcd_rgb565(248, 108, 4);
            c_mid_lo = lcd_rgb565(225, 86, 6);
            c_bot    = lcd_rgb565(186, 76, 16);
        } else {
            c_top = lcd_rgb565(
                shade_ch(f->body_r, 0.42f), shade_ch(f->body_g, 0.42f), shade_ch(f->body_b, 0.42f));
            c_mid_hi = lcd_rgb565(
                shade_ch(f->body_r, 0.34f), shade_ch(f->body_g, 0.34f), shade_ch(f->body_b, 0.34f));
            c_mid_lo = lcd_rgb565(
                lerp_ch(shade_ch(f->body_r, 0.34f), 96, 0.45f),
                lerp_ch(shade_ch(f->body_g, 0.34f), 104, 0.45f),
                lerp_ch(shade_ch(f->body_b, 0.34f), 112, 0.45f));
            c_bot = lcd_rgb565(
                lerp_ch(shade_ch(f->body_r, 0.30f), 112, 0.78f),
                lerp_ch(shade_ch(f->body_g, 0.30f), 120, 0.78f),
                lerp_ch(shade_ch(f->body_b, 0.30f), 128, 0.78f));
        }

        fill_quad_solid(fb, top_x[i], top_y[i], top_x[i + 1], top_y[i + 1],
                        up_x[i + 1], up_y[i + 1], up_x[i], up_y[i], c_top);
        fill_quad_solid(fb, up_x[i], up_y[i], up_x[i + 1], up_y[i + 1],
                        mid_x[i + 1], mid_y[i + 1], mid_x[i], mid_y[i], c_mid_hi);
        fill_quad_solid(fb, mid_x[i], mid_y[i], mid_x[i + 1], mid_y[i + 1],
                        lo_x[i + 1], lo_y[i + 1], lo_x[i], lo_y[i], c_mid_lo);
        fill_quad_solid(fb, lo_x[i], lo_y[i], lo_x[i + 1], lo_y[i + 1],
                        bot_x[i + 1], bot_y[i + 1], bot_x[i], bot_y[i], c_bot);

        /* 小丑鱼白色条纹两侧的标志性加粗黑色描边 */
        if (f->is_clownfish && (i == 1 || i == 2 || i == 4 || i == 5 || i == 6 || i == 7)) {
            static const float k_stripe_off[3] = { -0.8f, 0.0f, 0.8f };
            for (int k = 0; k < 3; k++) {
                float ox = k_stripe_off[k];
                float a = (k == 1) ? 0.98f : 0.78f;
                draw_aa_line(fb, top_x[i] + ox, top_y[i], mid_x[i] + ox, mid_y[i], 10, 12, 18, a);
                draw_aa_line(fb, mid_x[i] + ox, mid_y[i], bot_x[i] + ox, bot_y[i], 10, 12, 18, a);
            }
        }
    }

    /* 4. 绘制立体明暗轮廓线（背部高光亮线 + 侧身过渡线 + 柔和淡白腹线） */
    uint8_t hi_r = shade_ch(f->fin_r, 1.06f);
    uint8_t hi_g = shade_ch(f->fin_g, 1.06f);
    uint8_t hi_b = shade_ch(f->fin_b, 1.06f);
    uint8_t sh_r = shade_ch(f->body_r, 0.65f);
    uint8_t sh_g = shade_ch(f->body_g, 0.65f);
    uint8_t sh_b = shade_ch(f->body_b, 0.65f);
    uint8_t belly_r = f->is_clownfish ? 245 : lerp_ch(f->body_r, 232, 0.76f);
    uint8_t belly_g = f->is_clownfish ? 140 : lerp_ch(f->body_g, 236, 0.76f);
    uint8_t belly_b = f->is_clownfish ?  30 : lerp_ch(f->body_b, 240, 0.76f);

    for (int i = 0; i < FISH_SEGS - 1; i++) {
        draw_aa_line(fb, top_x[i], top_y[i], top_x[i + 1], top_y[i + 1], hi_r, hi_g, hi_b, 0.96f);
        draw_aa_line(fb, up_x[i],  up_y[i],  up_x[i + 1],  up_y[i + 1],  hi_r, hi_g, hi_b, 0.48f);
        draw_aa_line(fb, mid_x[i], mid_y[i], mid_x[i + 1], mid_y[i + 1], f->body_r, f->body_g, f->body_b, 0.36f);
        draw_aa_line(fb, lo_x[i],  lo_y[i],  lo_x[i + 1],  lo_y[i + 1],  belly_r, belly_g, belly_b, 0.56f);
        draw_aa_line(fb, bot_x[i], bot_y[i], bot_x[i + 1], bot_y[i + 1], belly_r, belly_g, belly_b, 0.88f);
    }

    /* 5. 尾鳍：小丑鱼使用黑边橙色圆扇尾，其余小鱼使用分叉尾鳍 */
    int ti = FISH_SEGS - 1;
    float tyw = f->seg_yaw[ti];
    float twag = sinf(f->phase - 3.8f) * 3.0f;
    float tnx = -sinf(tyw);
    float tnz = cosf(tyw);
    float tbx = -cosf(tyw);
    float tbz = -sinf(tyw);
    float tail_l = f->length * 0.30f;

    if (f->is_clownfish) {
        float t0x, t0y, t1x, t1y, t2x, t2y, t3x, t3y;
        fish_proj(f->x, f->y, f->pitch, sx[ti], sy[ti], sz[ti], &t0x, &t0y);
        fish_proj(f->x, f->y, f->pitch,
                  sx[ti] + tbx * (tail_l * 0.88f) + tnx * twag, sy[ti] - f->height * 0.72f,
                  sz[ti] + tbz * (tail_l * 0.88f) + tnz * twag, &t1x, &t1y);
        fish_proj(f->x, f->y, f->pitch,
                  sx[ti] + tbx * (tail_l * 1.05f) + tnx * twag, sy[ti],
                  sz[ti] + tbz * (tail_l * 1.05f) + tnz * twag, &t2x, &t2y);
        fish_proj(f->x, f->y, f->pitch,
                  sx[ti] + tbx * (tail_l * 0.88f) + tnx * twag, sy[ti] + f->height * 0.70f,
                  sz[ti] + tbz * (tail_l * 0.88f) + tnz * twag, &t3x, &t3y);
        uint16_t c_tail = lcd_rgb565(245, 110, 8);
        fill_quad_solid(fb, t0x, t0y, t1x, t1y, t2x, t2y, t3x, t3y, c_tail);
        static const float k_tail_ox[3] = { 0.0f, 0.75f, -0.75f };
        static const float k_tail_oy[3] = { 0.0f, 0.75f, -0.75f };
        for (int k = 0; k < 3; k++) {
            float ox = k_tail_ox[k];
            float oy = k_tail_oy[k];
            float a = (k == 0) ? 0.98f : 0.72f;
            draw_aa_line(fb, t0x + ox, t0y + oy, t1x + ox, t1y + oy, 10, 12, 18, a);
            draw_aa_line(fb, t1x + ox, t1y + oy, t2x + ox, t2y + oy, 10, 12, 18, a);
            draw_aa_line(fb, t2x + ox, t2y + oy, t3x + ox, t3y + oy, 10, 12, 18, a);
            draw_aa_line(fb, t3x + ox, t3y + oy, t0x + ox, t0y + oy, 10, 12, 18, a);
        }
    } else {
        float t0x, t0y, t1x, t1y, t2x, t2y, t3x, t3y;
        fish_proj(f->x, f->y, f->pitch, sx[ti], sy[ti], sz[ti], &t0x, &t0y);
        fish_proj(f->x, f->y, f->pitch,
                  sx[ti] + tbx * tail_l + tnx * twag, sy[ti] - f->height * 0.86f, sz[ti] + tbz * tail_l + tnz * twag,
                  &t1x, &t1y);
        fish_proj(f->x, f->y, f->pitch,
                  sx[ti] + tbx * (tail_l * 0.48f) + tnx * (twag * 0.6f), sy[ti], sz[ti] + tbz * (tail_l * 0.48f) + tnz * (twag * 0.6f),
                  &t2x, &t2y);
        fish_proj(f->x, f->y, f->pitch,
                  sx[ti] + tbx * tail_l + tnx * twag, sy[ti] + f->height * 0.82f, sz[ti] + tbz * tail_l + tnz * twag,
                  &t3x, &t3y);
        draw_aa_line(fb, t0x, t0y, t1x, t1y, hi_r, hi_g, hi_b, 0.90f);
        draw_aa_line(fb, t1x, t1y, t2x, t2y, f->fin_r, f->fin_g, f->fin_b, 0.84f);
        draw_aa_line(fb, t2x, t2y, t3x, t3y, f->fin_r, f->fin_g, f->fin_b, 0.84f);
        draw_aa_line(fb, t3x, t3y, t0x, t0y, f->body_r, f->body_g, f->body_b, 0.88f);
    }

    /* 5. 背鳍与腹鳍 */
    float d0x, d0y, d1x, d1y, d2x, d2y;
    fish_proj(f->x, f->y, f->pitch, sx[3], sy[3] - hh[3] * 0.95f, sz[3], &d0x, &d0y);
    fish_proj(f->x, f->y, f->pitch, sx[5], sy[5] - hh[5] * 1.85f, sz[5], &d1x, &d1y);
    fish_proj(f->x, f->y, f->pitch, sx[6], sy[6] - hh[6] * 0.90f, sz[6], &d2x, &d2y);
    draw_aa_line(fb, d0x, d0y, d1x, d1y, hi_r, hi_g, hi_b, 0.86f);
    draw_aa_line(fb, d1x, d1y, d2x, d2y, f->fin_r, f->fin_g, f->fin_b, 0.78f);

    float v0x, v0y, v1x, v1y, v2x, v2y;
    fish_proj(f->x, f->y, f->pitch, sx[4], sy[4] + hh[4] * 0.82f, sz[4], &v0x, &v0y);
    fish_proj(f->x, f->y, f->pitch, sx[5], sy[5] + hh[5] * 1.55f, sz[5], &v1x, &v1y);
    fish_proj(f->x, f->y, f->pitch, sx[6], sy[6] + hh[6] * 0.80f, sz[6], &v2x, &v2y);
    draw_aa_line(fb, v0x, v0y, v1x, v1y, sh_r, sh_g, sh_b, 0.78f);
    draw_aa_line(fb, v1x, v1y, v2x, v2y, f->fin_r, f->fin_g, f->fin_b, 0.72f);

    /* 6. 左右双胸鳍（正面转身时两侧对称展开如小翅膀） */
    float flap = sinf(f->phase * 1.25f) * 1.8f;
    float p_yw = f->seg_yaw[2];
    float pnx = -sinf(p_yw);
    float pnz = cosf(p_yw);
    float pbx = -cosf(p_yw);
    float pbz = -sinf(p_yw);
    for (int side_i = 0; side_i < 2; side_i++) {
        float s = (side_i == 0) ? 1.0f : -1.0f;
        /* 仅在朝向观众或转身接近正面时清晰显示另一侧胸鳍 */
        float vis = (side_i == 0) ? 0.78f : (0.78f * sinf(f->yaw));
        if (vis < 0.14f) continue;

        float bx0, by0, bx1, by1, bx2, by2;
        fish_proj(f->x, f->y, f->pitch,
                  sx[2] + s * pnx * hw[2] * 0.90f, sy[2] + hh[2] * 0.16f, sz[2] + s * pnz * hw[2] * 0.90f,
                  &bx0, &by0);
        fish_proj(f->x, f->y, f->pitch,
                  sx[2] + s * pnx * (hw[2] + 4.8f) + pbx * 3.8f, sy[2] + hh[2] * 0.56f + flap,
                  sz[2] + s * pnz * (hw[2] + 4.8f) + pbz * 3.8f,
                  &bx1, &by1);
        fish_proj(f->x, f->y, f->pitch,
                  sx[2] + s * pnx * hw[2] * 0.80f + pbx * 2.2f, sy[2] + hh[2] * 0.40f,
                  sz[2] + s * pnz * hw[2] * 0.80f + pbz * 2.2f,
                  &bx2, &by2);
        draw_aa_line(fb, bx0, by0, bx1, by1, f->fin_r, f->fin_g, f->fin_b, vis);
        draw_aa_line(fb, bx1, by1, bx2, by2, f->body_r, f->body_g, f->body_b, vis * 0.82f);
    }

    /* 7. 正面鱼头截面轮廓、鱼嘴与对称双眼（转身时清晰呈现正面鱼脸） */
    float hyw = f->seg_yaw[0];
    float hnx = -sinf(hyw);
    float hnz = cosf(hyw);
    float face_vis = sinf(f->yaw); /* 0=纯侧面, 1=正对观众 */

    /* 7a. 饱满的圆形鱼脸轮廓（仅转身趋近正面时浮现） */
    if (face_vis > 0.20f) {
        float px_prev = 0.0f, py_prev = 0.0f;
        const int ring_steps = 10;
        for (int i = 0; i <= ring_steps; i++) {
            float a = (float)i * (2.0f * M_PI / (float)ring_steps);
            float rw = cosf(a) * hw[1] * 0.92f;
            float ry = sinf(a) * hh[1] * 0.88f;
            float px, py;
            fish_proj(f->x, f->y, f->pitch,
                      sx[1] + hnx * rw, sy[1] + ry, sz[1] + hnz * rw, &px, &py);
            if (i > 0) {
                float a_mid = a - M_PI / (float)ring_steps;
                float lt = 0.65f - 0.35f * sinf(a_mid);
                draw_aa_line(fb, px_prev, py_prev, px, py,
                             shade_ch(f->fin_r, lt), shade_ch(f->fin_g, lt), shade_ch(f->fin_b, lt),
                             0.58f * face_vis);
            }
            px_prev = px;
            py_prev = py;
        }
    }

    /* 7b. 鱼嘴（侧面呈微张吻端弧线，正面转身时呈圆润可爱的 O 形小嘴） */
    float mx, my;
    fish_proj(f->x, f->y, f->pitch, sx[0] + cosf(hyw) * 1.1f, sy[0] + hh[0] * 0.20f, sz[0] + sinf(hyw) * 1.1f, &mx, &my);
    if (face_vis > 0.28f) {
        /* 正面小圆嘴 */
        int mrad = (face_vis > 0.65f) ? 2 : 1;
        draw_circle_aa(fb, (int)lroundf(mx), (int)lroundf(my), mrad, hi_r, hi_g, hi_b, 0.92f * face_vis);
        blend_pixel(fb, (int)lroundf(mx), (int)lroundf(my), 12, 24, 38, 0.72f * face_vis);
    } else {
        /* 侧面小嘴弧线 */
        float m1x, m1y;
        fish_proj(f->x, f->y, f->pitch, sx[0] - cosf(hyw) * 2.2f, sy[0] + hh[0] * 0.30f, sz[0] - sinf(hyw) * 2.2f, &m1x, &m1y);
        draw_aa_line(fb, mx, my, m1x, m1y, hi_r, hi_g, hi_b, 0.85f);
    }

    /* 7c. 双眼（纯侧面显示靠前一只，转身正面时左右双眼对称出现！） */
    float ex_r, ey_r, ex_l, ey_l;
    fish_proj(f->x, f->y, f->pitch,
              sx[1] + hnx * hw[1] * 0.92f + cosf(hyw) * 1.2f, sy[1] - hh[1] * 0.22f,
              sz[1] + hnz * hw[1] * 0.92f + sinf(hyw) * 1.2f,
              &ex_r, &ey_r);
    fish_proj(f->x, f->y, f->pitch,
              sx[1] - hnx * hw[1] * 0.92f + cosf(hyw) * 1.2f, sy[1] - hh[1] * 0.22f,
              sz[1] - hnz * hw[1] * 0.92f + sinf(hyw) * 1.2f,
              &ex_l, &ey_l);

    /* 根据 Z 深度判断哪只眼靠前（侧面看时仅画近处那只，正面转身时两只都画） */
    float z_front = hnz;
    float r_vis = (z_front >= -0.15f) ? 1.0f : 0.0f;
    float l_vis = (-z_front >= -0.15f) ? 1.0f : 0.0f;
    if (r_vis > 0.5f) {
        draw_circle_aa(fb, (int)lroundf(ex_r), (int)lroundf(ey_r), 1, hi_r, hi_g, hi_b, 0.96f);
        blend_pixel(fb, (int)lroundf(ex_r), (int)lroundf(ey_r), 10, 18, 28, 0.85f);
    }
    if (l_vis > 0.5f) {
        draw_circle_aa(fb, (int)lroundf(ex_l), (int)lroundf(ey_l), 1, hi_r, hi_g, hi_b, 0.96f);
        blend_pixel(fb, (int)lroundf(ex_l), (int)lroundf(ey_l), 10, 18, 28, 0.85f);
    }

    /* 7d. 侧面鳃弧线（面向侧面时显示，正面时淡出） */
    float gill_vis = fabsf(cosf(hyw)) * 0.58f;
    if (gill_vis > 0.12f) {
        float gs = (hnz >= 0.0f) ? 1.0f : -1.0f;
        float g0x, g0y, g1x, g1y, g2x, g2y;
        fish_proj(f->x, f->y, f->pitch, sx[2] + gs * hnx * hw[2], sy[2] - hh[2] * 0.48f, sz[2] + gs * hnz * hw[2], &g0x, &g0y);
        fish_proj(f->x, f->y, f->pitch, sx[2] - cosf(hyw) * 1.4f + gs * hnx * hw[2], sy[2], sz[2] - sinf(hyw) * 1.4f + gs * hnz * hw[2], &g1x, &g1y);
        fish_proj(f->x, f->y, f->pitch, sx[2] + gs * hnx * hw[2], sy[2] + hh[2] * 0.45f, sz[2] + gs * hnz * hw[2], &g2x, &g2y);
        draw_aa_line(fb, g0x, g0y, g1x, g1y, sh_r, sh_g, sh_b, gill_vis);
        draw_aa_line(fb, g1x, g1y, g2x, g2y, sh_r, sh_g, sh_b, gill_vis);
    }
}

/** 更新侧视蝠鲼巡游、缓慢扇翼与不定时 360° 翻身状态 */
static void update_manta_side(manta_side_t *r, float dt)
{
    float ray_max_y = sand_surface_y(r->x) - 22.0f;

    r->y_timer -= dt;
    if (r->y_timer <= 0.0f) {
        r->target_y = rand_range(46.0f, ray_max_y - 4.0f);
        r->y_timer = rand_range(3.2f, 6.0f);
    }

    if (r->x < 48.0f) {
        r->target_dir = 1.0f;
    } else if (r->x > (LCD_WIDTH - 48.0f)) {
        r->target_dir = -1.0f;
    }

    /* 面向观众平滑 3D 转身（0 <-> PI，经过 PI/2 时呈现正面蝠鲼头鳍与大嘴） */
    float target_yaw = (r->target_dir > 0.0f) ? 0.0f : M_PI;
    float yaw_err = target_yaw - r->yaw;
    float turn_step = yaw_err * 2.1f;
    if (turn_step > 1.85f) turn_step = 1.85f;
    if (turn_step < -1.85f) turn_step = -1.85f;
    r->yaw += turn_step * dt;
    if (r->yaw < 0.0f) r->yaw = 0.0f;
    if (r->yaw > M_PI) r->yaw = M_PI;

    float downstroke = 0.5f + 0.5f * sinf(r->phase - 0.35f);
    float desired_vx = cosf(r->yaw) * r->base_speed * (0.68f + 0.44f * downstroke);
    r->vx += (desired_vx - r->vx) * (dt * 2.2f);

    float vy = (r->target_y - r->y) * 0.55f + sinf(r->phase) * 5.0f;
    r->x += r->vx * dt;
    r->y += vy * dt;

    if (r->y < 36.0f) r->y = 36.0f;
    /* 最下不超过当前 X 处沙壤顶层线条（为翼面下扑留出余量） */
    ray_max_y = sand_surface_y(r->x) - 22.0f;
    if (r->y > ray_max_y) r->y = ray_max_y;

    float target_pitch = atan2f(vy, fabsf(r->vx) + 16.0f) * 0.55f * cosf(r->yaw);
    r->pitch += (target_pitch - r->pitch) * (dt * 2.8f);

    /* 缓慢舒展的波浪扇翼节律（约 3.1 秒一次完整波浪传导） */
    r->phase += MANTA_FLAP_SPEED * dt;
    if (r->phase > 2.0f * M_PI) {
        r->phase -= 2.0f * M_PI;
    }

    /* 不定时触发缓入缓出 360° 翻身 */
    if (!r->rolling) {
        r->roll_cooldown -= dt;
        if (r->roll_cooldown <= 0.0f) {
            r->rolling = true;
            r->roll_progress = 0.0f;
            r->roll_duration = rand_range(2.4f, 3.2f);
            r->roll_dir = (rand() % 2 == 0) ? 1.0f : -1.0f;
        }
    } else {
        r->roll_progress += dt / r->roll_duration;
        if (r->roll_progress >= 1.0f) {
            r->rolling = false;
            r->roll_progress = 0.0f;
            r->roll_angle = 0.0f;
            r->roll_cooldown = rand_range(4.0f, 8.0f);
        } else {
            float eased = 0.5f - 0.5f * cosf(M_PI * r->roll_progress);
            r->roll_angle = r->roll_dir * (2.0f * M_PI * eased);
        }
    }
}

/** 计算某一点处波浪扇翼的相位值，用于翼面位移与动态明暗着色 */
static inline float manta_wave_phase(const manta_side_t *r, float u, float v)
{
    float wing_frac = fabsf(v) / r->wing_span;
    if (wing_frac > 1.25f) wing_frac = 1.25f;
    float chord_frac = (12.0f - u) / 26.0f;
    if (chord_frac < 0.0f) chord_frac = 0.0f;
    if (chord_frac > 1.2f) chord_frac = 1.2f;
    /* 双向行波：由肩部向翼尖传导(2.15) + 由前缘向后缘延迟(1.85) */
    return r->phase - wing_frac * 2.15f - chord_frac * 1.85f;
}

/**
 * @brief 将蝠鲼局部 3D 坐标 (u=前后, v=左右翼展, z=上下厚度) 投影到侧视 3/4 视角屏幕坐标
 * @note  翅膀采用双向行波（翼根→翼尖 + 前缘→后缘），挥动时呈柔顺 S 形波浪；
 *        转身采用真实 3D yaw 旋转，经过 PI/2 时正面展示头鳍、宽口与展翼。
 */
static void manta_project_side(const manta_side_t *r,
                               float u, float v, float z,
                               float cos_roll, float sin_roll,
                               float cos_pitch, float sin_pitch,
                               float *ox, float *oy)
{
    /* 1. 双向波浪形缓慢扇翼 */
    float side = (v >= 0.0f) ? 1.0f : -1.0f;
    float abs_v = fabsf(v);
    float wing_frac = abs_v / r->wing_span;
    if (wing_frac > 1.2f) wing_frac = 1.2f;

    float wp = manta_wave_phase(r, u, v);
    float wave = sinf(wp) + 0.22f * sinf(wp * 2.0f - 0.6f); /* 柔顺 S 形波浪 */
    float flap_ang = wave * 0.56f * wing_frac;

    const float root_v = 4.6f;
    if (abs_v > root_v) {
        float arm = abs_v - root_v;
        v = side * (root_v + arm * cosf(flap_ang));
        z += arm * sinf(flap_ang) + wave * (wing_frac * wing_frac) * 5.2f;
        u -= wave * (wing_frac * wing_frac) * 1.8f;
    } else {
        /* 躯干处随波浪极轻微呼吸起伏 */
        z += sinf(wp) * 1.0f;
    }

    /* 2. 绕纵轴 360° 翻滚 */
    float v1 = v * cos_roll - z * sin_roll;
    float z1 = v * sin_roll + z * cos_roll;

    /* 3. 绕横轴轻微俯仰 */
    float u2 = u * cos_pitch + z1 * sin_pitch;
    float z2 = -u * sin_pitch + z1 * cos_pitch;

    /* 4. 真实 3D 偏航旋转（0=向右, PI/2=正对镜头, PI=向左） */
    float cy = cosf(r->yaw);
    float sy = sinf(r->yaw);
    float wx = u2 * cy - v1 * sy;
    float wz = u2 * sy + v1 * cy;
    float wy = z2;

    /* 5. 侧俯 3/4 观察角投影（俯角约 26°，清晰呈现侧视身体厚度与波浪翼面） */
    const float cos_cam = 0.89f;
    const float sin_cam = 0.46f;
    float screen_y = -wy * cos_cam + wz * sin_cam;
    float depth = wz * cos_cam + wy * sin_cam;

    float persp = 155.0f / (155.0f - depth);
    *ox = r->x + wx * persp;
    *oy = r->y + screen_y * persp;
}

/** 绘制插画级侧视 3D 抗锯齿线条蝠鲼 */
static void draw_manta_side(uint16_t *fb, const manta_side_t *r)
{
    float cos_roll = cosf(r->roll_angle);
    float sin_roll = sinf(r->roll_angle);
    float cos_pitch = cosf(r->pitch);
    float sin_pitch = sinf(r->pitch);

    bool ventral_up = (cos_roll < 0.0f);
    uint8_t br = ventral_up ? r->ventral_r : r->dorsal_r;
    uint8_t bg = ventral_up ? r->ventral_g : r->dorsal_g;
    uint8_t bb = ventral_up ? r->ventral_b : r->dorsal_b;

    const float half_span = r->wing_span;
    const float neck_u = 11.0f;
    const float neck_v = 6.6f;
    const float tip_u = -3.0f;
    const float root_u = -13.0f;
    const float root_v = 5.0f;
    const float tail_base_u = -16.8f;

    /* 1. 先填充不透明 3D 躯干与双翼实心遮挡层：
     *    - 平时正常游动：背部呈深海靛紫，躯干下腹与扬起翼面底侧始终透出柔和偏暗的浅乳白色；
     *    - 360° 翻身至腹面朝上时：整个腹部与双翼底面呈柔和偏暗的浅乳白色。 */
    uint16_t dorsal_hi = lcd_rgb565(30, 34, 62);
    uint16_t dorsal_lo = lcd_rgb565(20, 24, 46);
    uint16_t belly_hi  = lcd_rgb565(138, 136, 130);
    uint16_t belly_lo  = lcd_rgb565(114, 112, 106);
    {
        /* 先绘制中央躯干，并让翼根与躯干共享同一波浪相位着色，消除身体与翼根之间的分界线 */
        float c0x, c0y, c1x, c1y, c2x, c2y, c3x, c3y;
        manta_project_side(r, neck_u,  neck_v,  1.2f, cos_roll, sin_roll, cos_pitch, sin_pitch, &c0x, &c0y);
        manta_project_side(r, neck_u, -neck_v,  1.2f, cos_roll, sin_roll, cos_pitch, sin_pitch, &c1x, &c1y);
        manta_project_side(r, root_u, -root_v,  0.8f, cos_roll, sin_roll, cos_pitch, sin_pitch, &c2x, &c2y);
        manta_project_side(r, root_u,  root_v,  0.8f, cos_roll, sin_roll, cos_pitch, sin_pitch, &c3x, &c3y);
        float c_area2 = (c1x - c0x) * (c2y - c0y) - (c1y - c0y) * (c2x - c0x)
                      + (c2x - c0x) * (c3y - c0y) - (c2y - c0y) * (c3x - c0x);
        bool torso_ventral = (c_area2 > 0.0f);
        float torso_wp = manta_wave_phase(r, (neck_u + root_u) * 0.5f, 0.0f);
        uint16_t torso_hi = torso_ventral ? belly_hi : dorsal_hi;
        uint16_t torso_lo = torso_ventral ? belly_lo : dorsal_lo;
        uint16_t torso_c = (cosf(torso_wp) >= 0.0f) ? torso_hi : torso_lo;
        if (!torso_ventral) {
            float b0x, b0y, b1x, b1y, b2x, b2y, b3x, b3y;
            manta_project_side(r, neck_u - 0.6f,  neck_v * 0.88f, -2.6f, cos_roll, sin_roll, cos_pitch, sin_pitch, &b0x, &b0y);
            manta_project_side(r, neck_u - 0.6f, -neck_v * 0.88f, -2.6f, cos_roll, sin_roll, cos_pitch, sin_pitch, &b1x, &b1y);
            manta_project_side(r, root_u + 0.6f, -root_v * 0.85f, -2.2f, cos_roll, sin_roll, cos_pitch, sin_pitch, &b2x, &b2y);
            manta_project_side(r, root_u + 0.6f,  root_v * 0.85f, -2.2f, cos_roll, sin_roll, cos_pitch, sin_pitch, &b3x, &b3y);
            fill_quad_solid(fb, b0x, b0y, b1x, b1y, b2x, b2y, b3x, b3y, belly_hi);
        }
        fill_quad_solid(fb, c0x, c0y, c1x, c1y, c2x, c2y, c3x, c3y, torso_c);

        const int fill_cols = 10;
        for (int side_i = 0; side_i < 2; side_i++) {
            float s = (side_i == 0) ? 1.0f : -1.0f;
            float p_lx = 0.0f, p_ly = 0.0f;
            float p_tx = 0.0f, p_ty = 0.0f;
            for (int col = 0; col <= fill_cols; col++) {
                float cf = (float)col / (float)fill_cols;
                float omt = 1.0f - cf;
                float lu = omt * omt * omt * neck_u
                         + 3.0f * omt * omt * cf * (neck_u - 0.5f)
                         + 3.0f * omt * cf * cf * (tip_u + 8.6f)
                         + cf * cf * cf * tip_u;
                float lv = s * (omt * omt * omt * neck_v
                         + 3.0f * omt * omt * cf * (half_span * 0.52f)
                         + 3.0f * omt * cf * cf * (half_span * 0.90f)
                         + cf * cf * cf * half_span);

                float tf = 1.0f - cf;
                float omtt = 1.0f - tf;
                float tu = omtt * omtt * omtt * tip_u
                         + 3.0f * omtt * omtt * tf * (tip_u - 4.0f)
                         + 3.0f * omtt * tf * tf * (root_u + 5.8f)
                         + tf * tf * tf * root_u;
                float tv = s * (omtt * omtt * omtt * half_span
                         + 3.0f * omtt * omtt * tf * (half_span * 0.62f)
                         + 3.0f * omtt * tf * tf * (half_span * 0.30f)
                         + tf * tf * tf * root_v);

                float lpx, lpy, tpx, tpy;
                manta_project_side(r, lu, lv, 1.4f * (1.0f - cf), cos_roll, sin_roll, cos_pitch, sin_pitch, &lpx, &lpy);
                manta_project_side(r, tu, tv, 1.0f * (1.0f - cf), cos_roll, sin_roll, cos_pitch, sin_pitch, &tpx, &tpy);
                if (col > 0) {
                    /* 通过屏幕投影四边形的有向面积（叉积）实时判定该翼面片当前朝向镜头的是背面还是底面：
                     * 正常平游时翅膀上扬露出底面，会自动切换为柔和偏暗的浅乳白色 */
                    float area2 = (lpx - p_lx) * (tpy - p_ly) - (lpy - p_ly) * (tpx - p_lx)
                                + (tpx - p_lx) * (p_ty - p_ly) - (tpy - p_ly) * (p_tx - p_lx);
                    bool quad_ventral = (s * area2 < 0.0f);
                    float wp = manta_wave_phase(r, (lu + tu) * 0.5f, (lv + tv) * 0.5f);
                    uint16_t hi_c = quad_ventral ? belly_hi : dorsal_hi;
                    uint16_t lo_c = quad_ventral ? belly_lo : dorsal_lo;
                    uint16_t fc = (cosf(wp) >= 0.0f) ? hi_c : lo_c;
                    /* 紧贴躯干的翼根面片在同侧朝向时强制与躯干同色，彻底去掉结合处分界线 */
                    if (col == 1 && quad_ventral == torso_ventral) {
                        fc = torso_c;
                    }
                    fill_quad_solid(fb, p_lx, p_ly, lpx, lpy, tpx, tpy, p_tx, p_ty, fc);
                }
                p_lx = lpx; p_ly = lpy;
                p_tx = tpx; p_ty = tpy;
            }
        }
    }

    /* 2. 左右胸翼外轮廓、肩折线与饱满双线前伸头鳍 */
    for (int side_i = 0; side_i < 2; side_i++) {
        float s = (side_i == 0) ? 1.0f : -1.0f;

        /* 翼前缘三次贝塞尔曲线 */
        const int lead_steps = 12;
        float px = 0.0f, py = 0.0f;
        for (int i = 0; i <= lead_steps; i++) {
            float t = (float)i / (float)lead_steps;
            float omt = 1.0f - t;
            float u = omt * omt * omt * neck_u
                    + 3.0f * omt * omt * t * (neck_u - 0.5f)
                    + 3.0f * omt * t * t * (tip_u + 8.6f)
                    + t * t * t * tip_u;
            float v = s * (omt * omt * omt * neck_v
                    + 3.0f * omt * omt * t * (half_span * 0.52f)
                    + 3.0f * omt * t * t * (half_span * 0.90f)
                    + t * t * t * half_span);
            float z = 1.6f * (1.0f - t);

            float sx, sy;
            manta_project_side(r, u, v, z, cos_roll, sin_roll, cos_pitch, sin_pitch, &sx, &sy);
            if (i > 0) {
                draw_aa_line(fb, px, py, sx, sy, br, bg, bb, 0.98f);
            }
            px = sx; py = sy;
        }

        /* 翼后缘三次贝塞尔曲线（深内凹） */
        const int trail_steps = 12;
        for (int i = 1; i <= trail_steps; i++) {
            float t = (float)i / (float)trail_steps;
            float omt = 1.0f - t;
            float u = omt * omt * omt * tip_u
                    + 3.0f * omt * omt * t * (tip_u - 4.0f)
                    + 3.0f * omt * t * t * (root_u + 5.8f)
                    + t * t * t * root_u;
            float v = s * (omt * omt * omt * half_span
                    + 3.0f * omt * omt * t * (half_span * 0.62f)
                    + 3.0f * omt * t * t * (half_span * 0.30f)
                    + t * t * t * root_v);
            float z = 1.2f * t;

            float sx, sy;
            manta_project_side(r, u, v, z, cos_roll, sin_roll, cos_pitch, sin_pitch, &sx, &sy);
            draw_aa_line(fb, px, py, sx, sy, br, bg, bb, 0.96f);
            px = sx; py = sy;
        }

        /* 尾根过渡弧 */
        const int pelvic_steps = 4;
        for (int i = 1; i <= pelvic_steps; i++) {
            float t = (float)i / (float)pelvic_steps;
            float u = root_u + (tail_base_u - root_u) * t;
            float v = s * root_v * (1.0f - t) + s * 1.1f * sinf(M_PI * t);
            float z = 0.8f * (1.0f - t);
            float sx, sy;
            manta_project_side(r, u, v, z, cos_roll, sin_roll, cos_pitch, sin_pitch, &sx, &sy);
            draw_aa_line(fb, px, py, sx, sy, br, bg, bb, 0.94f);
            px = sx; py = sy;
        }

        /* 双线饱满前伸头鳍 */
        const int lobe_steps = 6;
        float opx = 0.0f, opy = 0.0f;
        float ipx = 0.0f, ipy = 0.0f;
        for (int i = 0; i <= lobe_steps; i++) {
            float t = (float)i / (float)lobe_steps;
            float u_c = neck_u + 0.8f + 8.6f * sinf(t * M_PI * 0.5f);
            float v_c = s * (neck_v - 1.2f - 1.8f * t * t);
            float hw = 1.6f * sinf(M_PI * (0.18f + 0.80f * t));
            float z_l = -1.8f * t;

            float ox, oy, ix, iy;
            manta_project_side(r, u_c, v_c + s * hw, z_l, cos_roll, sin_roll, cos_pitch, sin_pitch, &ox, &oy);
            manta_project_side(r, u_c, v_c - s * hw, z_l - 0.3f, cos_roll, sin_roll, cos_pitch, sin_pitch, &ix, &iy);
            if (i > 0) {
                draw_aa_line(fb, opx, opy, ox, oy, br, bg, bb, 0.96f);
                draw_aa_line(fb, ipx, ipy, ix, iy, br, bg, bb, 0.90f);
            }
            opx = ox; opy = oy;
            ipx = ix; ipy = iy;
        }
        draw_aa_line(fb, opx, opy, ipx, ipy, br, bg, bb, 0.92f);
    }

    /* 2. 双线微凹宽口缘 */
    const int mouth_steps = 6;
    float mpx0 = 0.0f, mpy0 = 0.0f;
    float mpx1 = 0.0f, mpy1 = 0.0f;
    for (int i = 0; i <= mouth_steps; i++) {
        float t = (float)i / (float)mouth_steps;
        float v = (neck_v - 2.4f) * (1.0f - 2.0f * t);
        float u_top = neck_u + 0.2f - 2.2f * sinf(M_PI * t);
        float u_in  = neck_u - 1.2f - 2.4f * sinf(M_PI * t);
        float sx0, sy0, sx1, sy1;
        manta_project_side(r, u_top, v, -0.2f, cos_roll, sin_roll, cos_pitch, sin_pitch, &sx0, &sy0);
        manta_project_side(r, u_in,  v, -1.0f, cos_roll, sin_roll, cos_pitch, sin_pitch, &sx1, &sy1);
        if (i > 0) {
            draw_aa_line(fb, mpx0, mpy0, sx0, sy0, br, bg, bb, 0.92f);
            draw_aa_line(fb, mpx1, mpy1, sx1, sy1, r->detail_r, r->detail_g, r->detail_b, 0.62f);
        }
        mpx0 = sx0; mpy0 = sy0;
        mpx1 = sx1; mpy1 = sy1;
    }

    /* 3. 尾柄前的尖角小背鳍 */
    {
        float d0x, d0y, d1x, d1y, d2x, d2y;
        manta_project_side(r, root_u + 1.0f, 0.0f, 1.4f, cos_roll, sin_roll, cos_pitch, sin_pitch, &d0x, &d0y);
        manta_project_side(r, root_u - 1.8f, 0.0f, 5.4f, cos_roll, sin_roll, cos_pitch, sin_pitch, &d1x, &d1y);
        manta_project_side(r, tail_base_u + 0.4f, 0.0f, 1.2f, cos_roll, sin_roll, cos_pitch, sin_pitch, &d2x, &d2y);
        draw_aa_line(fb, d0x, d0y, d1x, d1y, br, bg, bb, 0.96f);
        draw_aa_line(fb, d1x, d1y, d2x, d2y, br, bg, bb, 0.96f);
    }

    /* 4. 眼点 / 腹面鳃裂线 */
    if (!ventral_up) {
        for (int side_i = 0; side_i < 2; side_i++) {
            float s = (side_i == 0) ? 1.0f : -1.0f;
            float ex, ey;
            manta_project_side(r, neck_u - 0.6f, s * (neck_v + 0.4f), 1.8f, cos_roll, sin_roll, cos_pitch, sin_pitch, &ex, &ey);
            blend_pixel(fb, (int)lroundf(ex), (int)lroundf(ey), r->detail_r, r->detail_g, r->detail_b, 1.0f);
            blend_pixel(fb, (int)lroundf(ex) + 1, (int)lroundf(ey), r->detail_r, r->detail_g, r->detail_b, 0.65f);
        }
    } else {
        for (int g = 0; g < 3; g++) {
            float gu = 3.2f - g * 3.0f;
            for (int side_i = 0; side_i < 2; side_i++) {
                float s = (side_i == 0) ? 1.0f : -1.0f;
                float gx0, gy0, gx1, gy1;
                manta_project_side(r, gu, s * 2.2f, -1.6f, cos_roll, sin_roll, cos_pitch, sin_pitch, &gx0, &gy0);
                manta_project_side(r, gu - 1.2f, s * (5.6f - g * 0.5f), -1.2f, cos_roll, sin_roll, cos_pitch, sin_pitch, &gx1, &gy1);
                draw_aa_line(fb, gx0, gy0, gx1, gy1, 95, 98, 108, 0.72f);
            }
        }
    }

    /* 5. 双线渐细长鞭尾 */
    float tlpx = 0.0f, tlpy = 0.0f;
    float trpx = 0.0f, trpy = 0.0f;
    for (int i = 0; i <= RAY_TAIL_PTS; i++) {
        float tt = (float)i / (float)RAY_TAIL_PTS;
        float u = tail_base_u - tt * r->tail_len;
        float v_mid = sinf(r->phase - 1.5f - tt * 2.8f) * (1.0f + tt * 4.5f);
        float z_mid = cosf(r->phase - 1.2f - tt * 2.4f) * (tt * 4.8f);
        float hw = 1.25f * (1.0f - tt) * (1.0f - tt * 0.4f);

        float lx, ly, rx, ry;
        manta_project_side(r, u, v_mid + hw, z_mid, cos_roll, sin_roll, cos_pitch, sin_pitch, &lx, &ly);
        manta_project_side(r, u, v_mid - hw, z_mid, cos_roll, sin_roll, cos_pitch, sin_pitch, &rx, &ry);
        if (i > 0) {
            float fade = 0.94f * (1.0f - tt * 0.35f);
            draw_aa_line(fb, tlpx, tlpy, lx, ly, br, bg, bb, fade);
            draw_aa_line(fb, trpx, trpy, rx, ry, br, bg, bb, fade);
        }
        tlpx = lx; tlpy = ly;
        trpx = rx; trpy = ry;
    }
}

/** 更新透明水母的伸缩脉冲推进与悠闲漂浮状态 */
static void update_jellyfish(jellyfish_t *j, float dt)
{
    j->wander_timer -= dt;
    if (j->wander_timer <= 0.0f) {
        /* 保持明显左/右斜向游动角度，让水母在全屏穿梭游动 */
        float sign = (rand() % 2 == 0) ? 1.0f : -1.0f;
        j->target_tilt = sign * rand_range(0.55f, 0.92f);
        j->wander_timer = rand_range(3.0f, 5.8f);
    }

    if (j->x < 38.0f) {
        j->target_tilt = rand_range(0.58f, 0.88f);
    } else if (j->x > (LCD_WIDTH - 38.0f)) {
        j->target_tilt = -rand_range(0.58f, 0.88f);
    }
    j->tilt += (j->target_tilt - j->tilt) * (dt * 1.8f);

    /* 非对称伸缩脉冲相位：快速收缩喷水向前推进，缓慢舒张滑翔沉降 */
    j->phase += JELLY_PULSE_SPEED * dt;
    if (j->phase > 2.0f * M_PI) {
        j->phase -= 2.0f * M_PI;
    }

    float thrust = fmaxf(0.0f, cosf(j->phase - 0.25f));
    float desired_vx = sinf(j->tilt) * (16.0f + thrust * 38.0f);
    float desired_vy = cosf(j->tilt) * (thrust * 36.0f - 10.0f);

    j->vx += (desired_vx - j->vx) * (dt * 2.4f);
    j->vy += (desired_vy - j->vy) * (dt * 2.4f);

    /* 水层边界柔和回弹（vy > 0 为向上，vy < 0 为向下） */
    float max_y = sand_surface_y(j->x) - 34.0f;
    if (j->y < 46.0f) {
        j->vy -= 34.0f * dt;
    } else if (j->y > max_y - 6.0f) {
        j->vy += 42.0f * dt;
    }

    j->x += j->vx * dt;
    j->y -= j->vy * dt;

    if (j->x < 24.0f) j->x = 24.0f;
    if (j->x > LCD_WIDTH - 24.0f) j->x = LCD_WIDTH - 24.0f;
    if (j->y < 32.0f) j->y = 32.0f;
    if (j->y > max_y) j->y = max_y;
}

/** 绘制半透明发光水母（伞盖伸缩 + 内部辐射纹 + 卷曲口腕与飘逸触手） */
static void draw_jellyfish(uint16_t *fb, const jellyfish_t *j)
{
    float raw = sinf(j->phase);
    float contract = (raw > 0.0f) ? powf(raw, 0.78f) : (raw * 0.60f);

    /* 收缩时伞盖变窄拉长，舒张时变宽变扁 */
    float rx = 11.5f * (1.0f - 0.28f * contract);
    float ry = 8.8f * (1.0f + 0.24f * contract);

    float ct = cosf(j->tilt);
    float st = sinf(j->tilt);

    /* 1. 连续平滑的浅乳白色半透明伞盖填充（无间隔线条，消除内部骨架感） */
    const int dome_steps = 12;
    int bound = (int)ceilf(fmaxf(rx, ry)) + 3;
    float inv_rx2 = 1.0f / (rx * rx);
    float inv_ry2 = 1.0f / (ry * ry);
    for (int dy = -bound; dy <= bound; dy++) {
        for (int dx = -bound; dx <= bound; dx++) {
            /* 逆旋转到水母局部坐标系 */
            float lx = (float)dx * ct + (float)dy * st;
            float ly = -(float)dx * st + (float)dy * ct;
            if (lx < -rx || lx > rx) {
                continue;
            }
            float rim_y = 1.4f * sinf(((lx + rx) / (2.0f * rx)) * 4.0f * M_PI);
            float d2 = lx * lx * inv_rx2 + ly * ly * inv_ry2;
            if (ly <= rim_y && d2 <= 1.0f) {
                /* 边缘与顶部略厚实，中心柔和半透明（0.34 ~ 0.56 浅乳白色） */
                float edge_glow = 0.34f + 0.22f * sqrtf(d2);
                blend_pixel(fb, (int)lroundf(j->x) + dx, (int)lroundf(j->y) + dy,
                            j->bell_r, j->bell_g, j->bell_b, edge_glow);
            }
        }
    }

    /* 2. 伞盖外轮廓（浅乳白色半透明发光轮廓，无内部骨架线条） */
    float px = 0.0f, py = 0.0f;
    for (int i = 0; i <= dome_steps; i++) {
        float a = M_PI * ((float)i / (float)dome_steps);
        float lx = -cosf(a) * rx;
        float ly = -sinf(a) * ry;
        float sx = j->x + lx * ct - ly * st;
        float sy = j->y + lx * st + ly * ct;
        if (i > 0) {
            draw_aa_line(fb, px, py, sx, sy, j->bell_r, j->bell_g, j->bell_b, 0.90f);
        }
        px = sx; py = sy;
    }

    /* 波浪形伞缘底边 */
    const int rim_steps = 10;
    px = 0.0f; py = 0.0f;
    for (int i = 0; i <= rim_steps; i++) {
        float t = (float)i / (float)rim_steps;
        float lx = -rx + 2.0f * rx * t;
        float ly = 1.4f * sinf(t * 4.0f * M_PI);
        float sx = j->x + lx * ct - ly * st;
        float sy = j->y + lx * st + ly * ct;
        if (i > 0) {
            draw_aa_line(fb, px, py, sx, sy, j->bell_r, j->bell_g, j->bell_b, 0.68f);
        }
        px = sx; py = sy;
    }

    /* 3. 飘逸拖尾触手（随伸缩波浪向后滞后摆动，末端渐隐） */
    for (int t_i = 0; t_i < JELLY_TENTACLES; t_i++) {
        float span_f = ((float)t_i / (float)(JELLY_TENTACLES - 1)) * 2.0f - 1.0f;
        float base_lx = span_f * rx * 0.72f;
        bool is_oral = (t_i == 1 || t_i == 3);
        float tent_len = is_oral ? 22.0f : (16.0f + (t_i % 2) * 4.0f);

        float tpx = 0.0f, tpy = 0.0f;
        for (int s = 0; s <= JELLY_TENT_SEGS; s++) {
            float tf = (float)s / (float)JELLY_TENT_SEGS;
            float wave = sinf(j->phase - tf * 2.6f + (float)t_i * 0.9f) * (1.2f + tf * 3.8f);
            float lx = base_lx * (1.0f - tf * 0.2f) + wave;
            float ly = 1.0f + tf * tent_len;
            float sx = j->x + lx * ct - ly * st;
            float sy = j->y + lx * st + ly * ct;
            if (s > 0) {
                float alpha = (is_oral ? 0.64f : 0.48f) * (1.0f - tf * 0.55f);
                draw_aa_line(fb, tpx, tpy, sx, sy,
                             is_oral ? j->inner_r : j->bell_r,
                             is_oral ? j->inner_g : j->bell_g,
                             is_oral ? j->inner_b : j->bell_b, alpha);
            }
            tpx = sx; tpy = sy;
        }
    }
}

/** 更新并绘制缓缓上升的气泡 */
static void update_and_draw_bubbles(uint16_t *fb, float dt)
{
    for (int i = 0; i < NUM_BUBBLES; i++) {
        bubble_t *b = &s_bubbles[i];
        b->y -= b->vy * dt;
        b->sway_phase += 2.2f * dt;
        float dx = b->x + sinf(b->sway_phase) * 3.0f;

        if (b->y < 14.0f) {
            /* 从水草丛附近重新冒出 */
            static const float k_bubble_src[5] = { 24.0f, 64.0f, 138.0f, 186.0f, 218.0f };
            float src_x = k_bubble_src[rand() % 5] + rand_range(-8.0f, 8.0f);
            b->x = src_x;
            b->y = sand_surface_y(src_x) - rand_range(12.0f, 36.0f);
            b->vy = rand_range(14.0f, 26.0f);
            b->radius = (rand() % 2) + 1;
        }
        draw_circle_aa(fb, (int)lroundf(dx), (int)lroundf(b->y), b->radius, 148, 210, 240, 0.48f);
    }
}

/** 实心小圆填充辅助（用于海马圆润 S 形躯干与头部，形成不透明图层遮挡） */
static void fill_circle_solid(uint16_t *fb, float cx, float cy, float r, uint16_t color)
{
    int x0 = (int)floorf(cx - r);
    int x1 = (int)ceilf(cx + r);
    int y0 = (int)floorf(cy - r);
    int y1 = (int)ceilf(cy + r);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= LCD_WIDTH) x1 = LCD_WIDTH - 1;
    if (y1 >= LCD_HEIGHT) y1 = LCD_HEIGHT - 1;
    float r2 = r * r;
    for (int y = y0; y <= y1; y++) {
        float dy = (float)y - cy;
        float dy2 = dy * dy;
        uint16_t *row = fb + y * LCD_WIDTH;
        for (int x = x0; x <= x1; x++) {
            float dx = (float)x - cx;
            if (dx * dx + dy2 <= r2) {
                row[x] = color;
            }
        }
    }
}

/** 更新海马水平游动、上下沉浮与鳍尾相位 */
static void update_seahorse(seahorse_t *sh, float dt_sec)
{
    sh->bob_phase  += dt_sec * 2.1f;
    sh->fin_phase  += dt_sec * 16.0f;
    sh->tail_phase += dt_sec * 2.6f;

    /* 缓慢切换目标水层高度，形成自然的游来游去 + 上下沉浮 */
    sh->bob_timer -= dt_sec;
    if (sh->bob_timer <= 0.0f) {
        sh->bob_timer = rand_range(2.4f, 4.8f);
        float floor_y = sand_surface_y(sh->x) - 28.0f;
        if (floor_y < 76.0f) floor_y = 76.0f;
        sh->bob_y = rand_range(52.0f, floor_y);
    }

    float target_vx = sh->facing * sh->base_speed;
    sh->vx += (target_vx - sh->vx) * (dt_sec * 2.2f);
    sh->x += sh->vx * dt_sec;

    /* 碰撞左右边界掉头 */
    const float margin = 24.0f;
    if (sh->x < margin) {
        sh->x = margin;
        sh->facing = 1.0f;
    } else if (sh->x > (float)LCD_WIDTH - margin) {
        sh->x = (float)LCD_WIDTH - margin;
        sh->facing = -1.0f;
    }

    /* 垂直方向向目标水层平滑靠近，并叠加明显的上下沉浮正弦波 */
    float desired_y = sh->bob_y + sinf(sh->bob_phase) * 9.0f;
    sh->y += (desired_y - sh->y) * (dt_sec * 2.6f);

    float max_y = sand_surface_y(sh->x) - 22.0f;
    if (sh->y < 38.0f) sh->y = 38.0f;
    if (sh->y > max_y) sh->y = max_y;
}

/** 绘制侧视立体海马（长吻、冠冕、鼓腹节纹、高频扇动背鳍与卷曲螺旋尾） */
static void draw_seahorse(uint16_t *fb, const seahorse_t *sh)
{
    float d = sh->facing; /* +1=向右, -1=向左 */
    float sway = sinf(sh->tail_phase) * 1.4f;
    float bob_tilt = cosf(sh->bob_phase) * 0.08f;

    /* 1. 高频扇动的半透明小背鳍（画在身体后侧） */
    float fin_wag = sinf(sh->fin_phase) * 2.4f;
    float fx0 = sh->x - d * 3.8f, fy0 = sh->y - 1.5f;
    float fx1 = sh->x - d * (9.2f + fin_wag * 0.5f), fy1 = sh->y - 4.2f + fin_wag * 0.35f;
    float fx2 = sh->x - d * (8.6f - fin_wag * 0.4f), fy2 = sh->y + 2.8f + fin_wag * 0.25f;
    float fx3 = sh->x - d * 3.5f, fy3 = sh->y + 3.2f;
    fill_quad_solid(fb, fx0, fy0, fx1, fy1, fx2, fy2, fx3, fy3, lcd_rgb565(225, 198, 128));
    draw_aa_line(fb, fx0, fy0, fx1, fy1, 255, 236, 178, 0.85f);
    draw_aa_line(fb, fx1, fy1, fx2, fy2, 255, 236, 178, 0.85f);
    draw_aa_line(fb, fx2, fy2, fx3, fy3, 255, 236, 178, 0.85f);

    /* 2. 躯干 S 形脊柱与腹部饱满填充 */
    uint16_t c_body  = lcd_rgb565(236, 176, 56);  /* 金琥珀主色 */
    uint16_t c_belly = lcd_rgb565(238, 224, 186); /* 浅乳黄肚皮 */
    uint16_t c_dark  = lcd_rgb565(168, 108, 24);  /* 背部暗纹 */

    static const struct { float ox, oy, r; } k_spine[] = {
        {  0.2f, -11.5f, 4.4f }, /* 头部 */
        { -1.2f,  -7.2f, 3.0f }, /* 颈部 */
        { -1.0f,  -2.2f, 4.8f }, /* 上胸 */
        {  0.4f,   2.8f, 5.4f }, /* 鼓腹 */
        { -0.4f,   7.4f, 4.1f }, /* 下腹 */
        { -1.6f,  11.4f, 2.7f }, /* 尾根 */
    };
    for (int i = 0; i < 6; i++) {
        float px = sh->x + d * (k_spine[i].ox + k_spine[i].oy * bob_tilt);
        float py = sh->y + k_spine[i].oy;
        fill_circle_solid(fb, px, py, k_spine[i].r, c_body);
    }
    /* 浅色腹部高光 */
    fill_circle_solid(fb, sh->x + d * 2.1f, sh->y + 1.8f, 3.2f, c_belly);
    fill_circle_solid(fb, sh->x + d * 1.4f, sh->y + 5.6f, 2.5f, c_belly);

    /* 3. 身体分节骨环横纹 */
    for (int i = 0; i < 4; i++) {
        float ry = sh->y - 2.0f + (float)i * 3.0f;
        float lx = sh->x - d * 4.2f;
        float rx = sh->x + d * (4.2f - (i == 3 ? 1.2f : 0.0f));
        draw_aa_line(fb, lx, ry, rx, ry + 0.6f, 168, 108, 24, 0.55f);
    }

    /* 4. 卷曲螺旋尾巴（随 tail_phase 轻微摆动） */
    float tx_prev = sh->x - d * 1.6f;
    float ty_prev = sh->y + 11.4f;
    for (int i = 1; i <= 10; i++) {
        float t = (float)i / 10.0f;
        float ang = -0.35f + t * 4.35f;
        float rad = 5.4f * (1.0f - t * 0.66f);
        float tx = sh->x + d * (2.6f - cosf(ang) * rad + sway * t);
        float ty = sh->y + 13.6f + sinf(ang) * rad * 0.92f;
        float thickness = 2.3f * (1.0f - t * 0.68f);
        fill_circle_solid(fb, tx, ty, thickness, (t > 0.65f) ? c_dark : c_body);
        draw_aa_line(fb, tx_prev, ty_prev, tx, ty, 255, 224, 136, 0.72f);
        tx_prev = tx;
        ty_prev = ty;
    }

    /* 5. 长管状吻部、头顶小冠冕与眼睛 */
    float hx = sh->x + d * 0.2f;
    float hy = sh->y - 11.5f;
    /* 长吻 */
    float sx0 = hx + d * 3.2f, sy0 = hy + 0.2f;
    float sx1 = hx + d * 9.8f, sy1 = hy + 1.4f;
    draw_aa_line(fb, sx0, sy0 - 1.1f, sx1, sy1 - 0.6f, 236, 176, 56, 0.96f);
    draw_aa_line(fb, sx0, sy0,        sx1, sy1,        252, 212, 118, 0.98f);
    draw_aa_line(fb, sx0, sy0 + 1.1f, sx1, sy1 + 0.6f, 186, 128, 34, 0.94f);
    /* 头顶冠冕小棘 */
    draw_aa_line(fb, hx - d * 2.4f, hy - 3.6f, hx - d * 3.8f, hy - 6.2f, 255, 228, 146, 0.92f);
    draw_aa_line(fb, hx - d * 0.2f, hy - 4.2f, hx - d * 1.2f, hy - 6.8f, 255, 228, 146, 0.92f);
    /* 眼睛 */
    float ex = hx + d * 1.8f;
    float ey = hy - 0.8f;
    fill_circle_solid(fb, ex, ey, 1.6f, lcd_rgb565(20, 18, 16));
    blend_pixel(fb, (int)lroundf(ex + d * 0.4f), (int)lroundf(ey - 0.5f), 255, 255, 255, 1.0f);
}

/** 绘制静态水下丁达尔光束（仅在 init 预烘焙进 s_static_bg，零每帧开销） */
static void draw_static_light_rays(uint16_t *fb)
{
    static const struct { float top_x, half_w, slope, max_alpha; } k_rays[3] = {
        {  52.0f, 18.0f, 0.28f, 0.14f },
        { 126.0f, 26.0f, 0.22f, 0.16f },
        { 194.0f, 16.0f, 0.26f, 0.11f },
    };
    for (int y = 0; y < 178; y++) {
        float fy = (float)y;
        float vfade = 1.0f - fy / 178.0f;
        vfade *= vfade;
        for (int r = 0; r < 3; r++) {
            float cx = k_rays[r].top_x + fy * k_rays[r].slope;
            float hw = k_rays[r].half_w + fy * 0.10f;
            int x0 = (int)floorf(cx - hw);
            int x1 = (int)ceilf(cx + hw);
            if (x0 < 0) x0 = 0;
            if (x1 >= LCD_WIDTH) x1 = LCD_WIDTH - 1;
            for (int x = x0; x <= x1; x++) {
                float d = fabsf((float)x - cx) / hw;
                float edge = 1.0f - d;
                float a = k_rays[r].max_alpha * vfade * edge * edge;
                if (a > 0.008f) {
                    blend_pixel(fb, x, y, 165, 228, 248, a);
                }
            }
        }
    }
}

/** 绘制静态远景礁石、小珊瑚剪影与沙床鹅卵石（仅在 init 预烘焙，零每帧开销） */
static void draw_static_rocks_and_pebbles(uint16_t *fb)
{
    /* 两块低对比度远景礁石 */
    float r1y = sand_surface_y(104.0f) + 2.0f;
    fill_circle_solid(fb, 98.0f,  r1y, 13.0f, lcd_rgb565(22, 34, 48));
    fill_circle_solid(fb, 110.0f, r1y + 3.0f, 10.0f, lcd_rgb565(26, 40, 54));
    draw_aa_line(fb, 89.0f, r1y - 8.5f, 101.0f, r1y - 12.2f, 92, 138, 168, 0.30f);

    float r2y = sand_surface_y(172.0f) + 2.0f;
    fill_circle_solid(fb, 172.0f, r2y + 2.0f, 11.0f, lcd_rgb565(24, 36, 50));
    /* 远景礁石上的小珊瑚枝剪影 */
    draw_aa_line(fb, 171.0f, r2y - 7.0f, 168.0f, r2y - 18.0f, 110, 128, 148, 0.38f);
    draw_aa_line(fb, 171.0f, r2y - 7.0f, 175.0f, r2y - 17.0f, 110, 128, 148, 0.38f);
    draw_aa_line(fb, 169.5f, r2y - 12.0f, 164.0f, r2y - 16.0f, 110, 128, 148, 0.32f);

    /* 沙床上的圆润鹅卵石 */
    static const struct { float x, dy, r; } k_pebbles[4] = {
        {  46.0f,  9.0f, 3.2f },
        {  86.0f, 13.0f, 2.8f },
        { 146.0f, 11.0f, 3.4f },
        { 208.0f,  8.0f, 2.6f },
    };
    for (int i = 0; i < 4; i++) {
        float py = sand_surface_y(k_pebbles[i].x) + k_pebbles[i].dy;
        fill_circle_solid(fb, k_pebbles[i].x, py, k_pebbles[i].r, lcd_rgb565(98, 92, 82));
        blend_pixel(fb, (int)k_pebbles[i].x - 1, (int)py - 1, 200, 188, 166, 0.45f);
    }
}

/** 更新并绘制缓慢斜向漂浮的水中微粒（浮游物） */
static void update_and_draw_plankton(uint16_t *fb, float dt)
{
    for (int i = 0; i < NUM_PLANKTON; i++) {
        plankton_t *p = &s_plankton[i];
        p->phase += dt * 1.8f;
        p->x += p->vx * dt;
        p->y += p->vy * dt + sinf(p->phase) * 0.12f;

        if (p->x < 2.0f) p->x = (float)LCD_WIDTH - 4.0f;
        if (p->x > (float)LCD_WIDTH - 2.0f) p->x = 4.0f;
        if (p->y < 14.0f) p->y = sand_surface_y(p->x) - 10.0f;
        if (p->y > sand_surface_y(p->x) - 6.0f) p->y = 18.0f;

        float a = 0.22f + 0.16f * (0.5f + 0.5f * sinf(p->phase));
        blend_pixel(fb, (int)lroundf(p->x), (int)lroundf(p->y), 205, 240, 255, a);
    }
}

/** 模拟透过弧面玻璃与流动海水产生的缓慢折射扭曲 */
static inline void water_refract_warp(float x, float y, float *ox, float *oy)
{
    *ox = x + 1.85f * sinf(y * 0.085f + s_time * 1.6f)
            + 0.75f * sinf(y * 0.21f - s_time * 2.4f + x * 0.04f);
    *oy = y + 0.90f * sinf(x * 0.075f - s_time * 1.3f);
}

/** 绘制带微光晕染、水下折射扭曲及呼吸粗细变化的柔美细线（用于深海静谧风时钟笔画） */
static void draw_mystic_stroke(uint16_t *fb, float x0, float y0, float x1, float y1,
                               uint8_t mr, uint8_t mg, uint8_t mb,
                               uint8_t cr, uint8_t cg, uint8_t cb,
                               float alpha, float breath)
{
    const int subs = 4;
    float px = 0.0f, py = 0.0f;
    float core_off = 0.20f + 0.90f * breath;   /* 呼吸时线条从细变粗 */
    float glow_off = 1.00f + 1.35f * breath;   /* 呼吸时外层光晕同步扩开 */
    float glow_a   = alpha * (0.18f + 0.30f * breath);
    float core_a   = alpha * (0.85f + 0.30f * breath);

    for (int i = 0; i <= subs; i++) {
        float t = (float)i / (float)subs;
        float wx, wy;
        water_refract_warp(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, &wx, &wy);
        if (i > 0) {
            /* 外层呼吸柔光晕 */
            draw_aa_line(fb, px, py - glow_off, wx, wy - glow_off, mr, mg, mb, glow_a);
            draw_aa_line(fb, px, py + glow_off, wx, wy + glow_off, mr, mg, mb, glow_a);
            draw_aa_line(fb, px - glow_off, py, wx - glow_off, wy, mr, mg, mb, glow_a * 0.85f);
            draw_aa_line(fb, px + glow_off, py, wx + glow_off, wy, mr, mg, mb, glow_a * 0.85f);
            /* 中层加粗主体（随 breath 从细到粗） */
            if (breath > 0.12f) {
                draw_aa_line(fb, px, py - core_off, wx, wy - core_off, cr, cg, cb, alpha * 0.65f * breath);
                draw_aa_line(fb, px, py + core_off, wx, wy + core_off, cr, cg, cb, alpha * 0.65f * breath);
                draw_aa_line(fb, px - core_off, py, wx - core_off, wy, cr, cg, cb, alpha * 0.55f * breath);
                draw_aa_line(fb, px + core_off, py, wx + core_off, wy, cr, cg, cb, alpha * 0.55f * breath);
            }
            /* 最内层明亮发光核心线 */
            draw_aa_line(fb, px, py, wx, wy, 215, 248, 255, core_a);
        }
        px = wx;
        py = wy;
    }
}

/** 字体 0：极简圆润无衬线（Apple Watch 风格） */
static void draw_font_sans(uint16_t *fb, int digit, float x0, float y0, float w, float h,
                           uint8_t mr, uint8_t mg, uint8_t mb,
                           uint8_t cr, uint8_t cg, uint8_t cb,
                           float alpha, float breath)
{
    static const uint8_t k_zero[]    = { 12, 50,0, 74,4, 90,18, 94,50, 90,82, 74,96, 50,100, 26,96, 10,82, 6,50, 10,18, 26,4, 50,0 };
    static const uint8_t k_one[]     = { 2, 28,22, 54,0, 54,100 };
    static const uint8_t k_two[]     = { 9, 12,24, 24,6, 50,0, 76,6, 88,24, 84,44, 62,64, 12,100, 90,100 };
    static const uint8_t k_three[]   = { 11, 16,18, 30,4, 54,0, 78,6, 88,22, 78,42, 52,48, 80,56, 90,76, 76,94, 50,100, 16,86 };
    static const uint8_t k_four[]    = { 4, 72,100, 72,0, 10,68, 92,68 };
    static const uint8_t k_five[]    = { 9, 86,2, 22,2, 16,44, 48,38, 76,46, 90,66, 82,88, 52,100, 18,88 };
    static const uint8_t k_six[]     = { 11, 78,6, 52,0, 26,12, 12,38, 10,68, 24,92, 52,100, 80,90, 90,68, 78,48, 50,42, 16,56 };
    static const uint8_t k_seven[]   = { 3, 12,2, 90,2, 42,100 };
    static const uint8_t k_eight[]   = { 12, 50,46, 24,38, 16,22, 26,6, 50,0, 74,6, 84,22, 76,38, 50,46, 18,58, 14,78, 28,94, 50,100 };
    static const uint8_t k_eight_b[] = { 4, 50,100, 72,94, 86,78, 82,58, 50,46 };
    static const uint8_t k_nine[]    = { 11, 86,44, 52,56, 22,48, 12,28, 22,8, 50,0, 76,8, 90,30, 88,64, 72,90, 44,100, 22,92 };

    const uint8_t *poly1 = NULL, *poly2 = NULL;
    switch (digit) {
    case 0: poly1 = k_zero; break;
    case 1: poly1 = k_one; break;
    case 2: poly1 = k_two; break;
    case 3: poly1 = k_three; break;
    case 4: poly1 = k_four; break;
    case 5: poly1 = k_five; break;
    case 6: poly1 = k_six; break;
    case 7: poly1 = k_seven; break;
    case 8: poly1 = k_eight; poly2 = k_eight_b; break;
    case 9: poly1 = k_nine; break;
    default: return;
    }
    const uint8_t *polys[2] = { poly1, poly2 };
    for (int k = 0; k < 2; k++) {
        const uint8_t *p = polys[k];
        if (!p) continue;
        int segs = p[0];
        for (int i = 0; i < segs; i++) {
            float sx0 = x0 + (float)p[1 + i * 2] * 0.01f * w;
            float sy0 = y0 + (float)p[2 + i * 2] * 0.01f * h;
            float sx1 = x0 + (float)p[3 + i * 2] * 0.01f * w;
            float sy1 = y0 + (float)p[4 + i * 2] * 0.01f * h;
            draw_mystic_stroke(fb, sx0, sy0, sx1, sy1, mr, mg, mb, cr, cg, cb, alpha, breath);
        }
    }
}

/** 字体 1：古典优雅衬线（修长弧线 + 精致微衬线） */
static void draw_font_serif(uint16_t *fb, int digit, float x0, float y0, float w, float h,
                            uint8_t mr, uint8_t mg, uint8_t mb,
                            uint8_t cr, uint8_t cg, uint8_t cb,
                            float alpha, float breath)
{
    static const uint8_t k_zero[]    = { 8, 50,0, 84,18, 92,50, 84,82, 50,100, 16,82, 8,50, 16,18, 50,0 };
    static const uint8_t k_one[]     = { 3, 28,16, 52,0, 52,100 };
    static const uint8_t k_one_b[]   = { 1, 28,100, 76,100 };
    static const uint8_t k_two[]     = { 6, 14,22, 34,2, 70,2, 88,20, 82,42, 16,100, 88,100 };
    static const uint8_t k_three[]   = { 8, 16,18, 42,0, 78,8, 86,28, 62,48, 88,68, 76,94, 42,100, 14,84 };
    static const uint8_t k_four[]    = { 4, 72,100, 72,0, 10,68, 92,68 };
    static const uint8_t k_four_b[]  = { 1, 56,100, 88,100 };
    static const uint8_t k_five[]    = { 7, 84,2, 24,2, 18,44, 56,38, 86,54, 82,84, 48,100, 16,86 };
    static const uint8_t k_six[]     = { 9, 80,6, 48,0, 18,24, 12,62, 26,92, 58,100, 86,82, 84,56, 54,44, 18,60 };
    static const uint8_t k_seven[]   = { 4, 14,2, 88,2, 46,56, 36,100 };
    static const uint8_t k_seven_b[] = { 1, 30,54, 62,54 };
    static const uint8_t k_eight[]   = { 9, 50,48, 22,36, 22,14, 50,0, 78,14, 78,36, 50,48, 16,66, 20,90, 50,100 };
    static const uint8_t k_eight_b[] = { 3, 50,100, 80,90, 84,66, 50,48 };
    static const uint8_t k_nine[]    = { 9, 82,40, 50,54, 18,40, 16,18, 46,0, 78,12, 88,42, 80,80, 48,100, 20,92 };

    const uint8_t *poly1 = NULL, *poly2 = NULL;
    switch (digit) {
    case 0: poly1 = k_zero; break;
    case 1: poly1 = k_one; poly2 = k_one_b; break;
    case 2: poly1 = k_two; break;
    case 3: poly1 = k_three; break;
    case 4: poly1 = k_four; poly2 = k_four_b; break;
    case 5: poly1 = k_five; break;
    case 6: poly1 = k_six; break;
    case 7: poly1 = k_seven; poly2 = k_seven_b; break;
    case 8: poly1 = k_eight; poly2 = k_eight_b; break;
    case 9: poly1 = k_nine; break;
    default: return;
    }
    const uint8_t *polys[2] = { poly1, poly2 };
    for (int k = 0; k < 2; k++) {
        const uint8_t *p = polys[k];
        if (!p) continue;
        int segs = p[0];
        for (int i = 0; i < segs; i++) {
            float sx0 = x0 + (float)p[1 + i * 2] * 0.01f * w;
            float sy0 = y0 + (float)p[2 + i * 2] * 0.01f * h;
            float sx1 = x0 + (float)p[3 + i * 2] * 0.01f * w;
            float sy1 = y0 + (float)p[4 + i * 2] * 0.01f * h;
            draw_mystic_stroke(fb, sx0, sy0, sx1, sy1, mr, mg, mb, cr, cg, cb, alpha, breath);
        }
    }
}

/** 字体 2：发光微圆点阵（5x7 点阵，随呼吸膨大发光） */
static void draw_font_dots(uint16_t *fb, int digit, float x0, float y0, float w, float h,
                           uint8_t mr, uint8_t mg, uint8_t mb,
                           uint8_t cr, uint8_t cg, uint8_t cb,
                           float alpha, float breath)
{
    static const uint8_t k_bmp[10][7] = {
        { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, /* 0 */
        { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, /* 1 */
        { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F }, /* 2 */
        { 0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E }, /* 3 */
        { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, /* 4 */
        { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E }, /* 5 */
        { 0x0E, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x0E }, /* 6 */
        { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, /* 7 */
        { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, /* 8 */
        { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C }, /* 9 */
    };
    if (digit < 0 || digit > 9) return;
    for (int row = 0; row < 7; row++) {
        uint8_t bits = k_bmp[digit][row];
        for (int col = 0; col < 5; col++) {
            if (!(bits & (1 << (4 - col)))) continue;
            float gx = x0 + (float)col * (w / 4.0f);
            float gy = y0 + (float)row * (h / 6.0f);
            float wx, wy;
            water_refract_warp(gx, gy, &wx, &wy);
            int px = (int)lroundf(wx);
            int py = (int)lroundf(wy);
            blend_pixel(fb, px - 1, py, mr, mg, mb, alpha * (0.20f + 0.35f * breath));
            blend_pixel(fb, px + 1, py, mr, mg, mb, alpha * (0.20f + 0.35f * breath));
            blend_pixel(fb, px, py - 1, mr, mg, mb, alpha * (0.20f + 0.35f * breath));
            blend_pixel(fb, px, py + 1, mr, mg, mb, alpha * (0.20f + 0.35f * breath));
            if (breath > 0.35f) {
                blend_pixel(fb, px - 1, py - 1, mr, mg, mb, alpha * 0.25f * breath);
                blend_pixel(fb, px + 1, py - 1, mr, mg, mb, alpha * 0.25f * breath);
                blend_pixel(fb, px - 1, py + 1, mr, mg, mb, alpha * 0.25f * breath);
                blend_pixel(fb, px + 1, py + 1, mr, mg, mb, alpha * 0.25f * breath);
            }
            blend_pixel(fb, px, py, 215, 248, 255, alpha * (0.90f + 0.25f * breath));
        }
    }
}

/** 字体 3：极简细线七段（现代科技感） */
static void draw_font_7seg(uint16_t *fb, int digit, float x0, float y0, float w, float h,
                           uint8_t mr, uint8_t mg, uint8_t mb,
                           uint8_t cr, uint8_t cg, uint8_t cb,
                           float alpha, float breath)
{
    static const uint8_t k_seg_map[10] = {
        0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
    };
    if (digit < 0 || digit > 9) return;
    uint8_t mask = k_seg_map[digit];
    float x1 = x0 + w, ym = y0 + h * 0.5f, y1 = y0 + h;
    if (mask & 0x01) draw_mystic_stroke(fb, x0 + 2, y0, x1 - 2, y0, mr, mg, mb, cr, cg, cb, alpha, breath);
    if (mask & 0x02) draw_mystic_stroke(fb, x1, y0 + 2, x1, ym - 2, mr, mg, mb, cr, cg, cb, alpha, breath);
    if (mask & 0x04) draw_mystic_stroke(fb, x1, ym + 2, x1, y1 - 2, mr, mg, mb, cr, cg, cb, alpha, breath);
    if (mask & 0x08) draw_mystic_stroke(fb, x0 + 2, y1, x1 - 2, y1, mr, mg, mb, cr, cg, cb, alpha, breath);
    if (mask & 0x10) draw_mystic_stroke(fb, x0, ym + 2, x0, y1 - 2, mr, mg, mb, cr, cg, cb, alpha, breath);
    if (mask & 0x20) draw_mystic_stroke(fb, x0, y0 + 2, x0, ym - 2, mr, mg, mb, cr, cg, cb, alpha, breath);
    if (mask & 0x40) draw_mystic_stroke(fb, x0 + 2, ym, x1 - 2, ym, mr, mg, mb, cr, cg, cb, alpha, breath);
}

/** 统一分发当前选中的时钟字体样式 */
static void draw_clock_digit(uint16_t *fb, int digit, float x0, float y0, float w, float h,
                             uint8_t mr, uint8_t mg, uint8_t mb,
                             uint8_t cr, uint8_t cg, uint8_t cb,
                             float alpha, float breath)
{
    switch (s_clock_font) {
    case 1:  draw_font_serif(fb, digit, x0, y0, w, h, mr, mg, mb, cr, cg, cb, alpha, breath); break;
    case 2:  draw_font_dots(fb,  digit, x0, y0, w, h, mr, mg, mb, cr, cg, cb, alpha, breath); break;
    case 3:  draw_font_7seg(fb,  digit, x0, y0, w, h, mr, mg, mb, cr, cg, cb, alpha, breath); break;
    default: draw_font_sans(fb,  digit, x0, y0, w, h, mr, mg, mb, cr, cg, cb, alpha, breath); break;
    }
}

void fish_anim_set_clock_font(int font_style)
{
    if (font_style < 0) font_style = 0;
    if (font_style > 3) font_style = 3;
    s_clock_font = font_style;
}

/** 绘制极简圆润无衬线呼吸水印时钟（HH:MM），带水下玻璃折射与柔和微光 */
static void draw_bg_clock(uint16_t *fb)
{
    if (!s_show_clock) {
        return;
    }

    int hour = 12, min = 0;
    time_t now = 0;
    struct tm timeinfo = { 0 };
    time(&now);
    localtime_r(&now, &timeinfo);
    if (timeinfo.tm_year >= (2024 - 1900)) {
        /* NTP 已同步：显示真实北京时间（CST-8） */
        hour = timeinfo.tm_hour;
        min  = timeinfo.tm_min;
    } else {
        /* NTP 尚未同步：临时用内部计时过渡 */
        int total = (int)s_clock_sec % 86400;
        if (total < 0) total = 0;
        hour = total / 3600;
        min  = (total % 3600) / 60;
    }
    int digits[4] = { hour / 10, hour % 10, min / 10, min % 10 };

    const float dw = 22.0f;    /* 舒展圆润的现代无衬线字宽 */
    const float dh = 40.0f;    /* 干净利落的数字高度 */
    const float gap = 10.0f;   /* 均衡字距 */
    const float cgap = 18.0f;  /* 冒号区留白 */
    const float total_w = dw * 4.0f + gap * 2.0f + cgap;
    const float start_x = ((float)LCD_WIDTH - total_w) * 0.5f;
    const float top_y = 66.0f;

    /* 深海冷光配色：外层幽蓝水雾 + 内层珍珠青白微光 */
    const uint8_t mr = 108, mg = 196, mb = 222;
    const uint8_t cr = 194, cg = 238, cb = 248;
    /* 全体数字与冒号同步呼吸明暗（约 5.5 秒一次，平滑渐隐至若隐若现再柔光浮现） */
    float breath = 0.5f + 0.5f * sinf(s_time * 1.15f);
    float ease_b = breath * breath;
    float alpha = 0.05f + 0.26f * ease_b;

    for (int i = 0; i < 4; i++) {
        float x0 = start_x + (float)i * (dw + gap) + (i >= 2 ? (cgap - gap) : 0.0f);
        draw_clock_digit(fb, digits[i], x0, top_y, dw, dh, mr, mg, mb, cr, cg, cb, alpha, ease_b);
    }

    /* 圆润小圆点冒号（与数字同步呼吸粗细、发光并随水波轻微折射） */
    float col_x = start_x + dw * 2.0f + gap + (cgap - gap) * 0.5f;
    float cy[2] = { top_y + dh * 0.32f, top_y + dh * 0.68f };
    for (int i = 0; i < 2; i++) {
        float wx, wy;
        water_refract_warp(col_x, cy[i], &wx, &wy);
        int px = (int)lroundf(wx);
        int py = (int)lroundf(wy);
        blend_pixel(fb, px - 2, py, mr, mg, mb, alpha * 0.22f * ease_b);
        blend_pixel(fb, px + 2, py, mr, mg, mb, alpha * 0.22f * ease_b);
        blend_pixel(fb, px, py - 2, mr, mg, mb, alpha * 0.22f * ease_b);
        blend_pixel(fb, px, py + 2, mr, mg, mb, alpha * 0.22f * ease_b);
        blend_pixel(fb, px - 1, py, mr, mg, mb, alpha * (0.28f + 0.35f * ease_b));
        blend_pixel(fb, px + 1, py, mr, mg, mb, alpha * (0.28f + 0.35f * ease_b));
        blend_pixel(fb, px, py - 1, mr, mg, mb, alpha * (0.28f + 0.35f * ease_b));
        blend_pixel(fb, px, py + 1, mr, mg, mb, alpha * (0.28f + 0.35f * ease_b));
        blend_pixel(fb, px, py, 215, 248, 255, alpha * (0.90f + 0.25f * ease_b));
    }
}

void fish_anim_set_clock_visible(bool visible)
{
    s_show_clock = visible;
}

void fish_anim_init(void)
{
    srand(2026);
    s_time = 0.0f;

    /* 1. 预计算侧视水体垂直渐变背景（上层微亮深青蓝 → 底层深海暗蓝） */
    for (int y = 0; y < LCD_HEIGHT; y++) {
        float t = (float)y / (float)(LCD_HEIGHT - 1);
        uint8_t r = (uint8_t)(10.0f - t * 6.0f);
        uint8_t g = (uint8_t)(38.0f - t * 24.0f);
        uint8_t b = (uint8_t)(62.0f - t * 34.0f);
        s_bg_lut[y] = lcd_rgb565(r, g, b);
    }

    /* 2. 初始化 5 丛共 15 株植根于沙壤中的摇曳水草 */
    static const struct {
        float x;
        float h;
        float w;
        float sway;
        float lean;
        float phase;
        uint8_t r, g, b;
        float alpha;
    } k_plant_defs[NUM_PLANTS] = {
        /* 丛 1：左下侧 */
        {  18.0f, 64.0f, 2.2f, 10.0f, -4.0f, 0.0f,  52, 211, 153, 0.80f },
        {  26.0f, 48.0f, 0.0f,  8.0f,  5.0f, 0.7f,  16, 185, 129, 0.68f },
        {  34.0f, 36.0f, 1.6f,  6.5f,  8.0f, 1.3f, 110, 231, 183, 0.72f },
        /* 丛 2：中左 */
        {  58.0f, 52.0f, 1.8f,  9.0f, -5.0f, 1.8f,  45, 212, 191, 0.62f },
        {  66.0f, 74.0f, 2.5f, 11.5f,  2.0f, 2.3f,  52, 211, 153, 0.84f },
        {  75.0f, 44.0f, 0.0f,  7.5f,  7.0f, 2.9f, 110, 231, 183, 0.66f },
        /* 丛 3：中右（柔和后景） */
        { 132.0f, 46.0f, 0.0f,  8.5f, -6.0f, 3.4f,  45, 212, 191, 0.56f },
        { 140.0f, 62.0f, 2.0f, 10.0f,  1.0f, 3.9f,  52, 211, 153, 0.72f },
        { 149.0f, 38.0f, 1.5f,  6.5f,  6.0f, 4.4f,  16, 185, 129, 0.58f },
        /* 丛 4：右侧主草丛 */
        { 178.0f, 72.0f, 2.4f, 11.5f, -6.0f, 0.4f,  52, 211, 153, 0.82f },
        { 187.0f, 56.0f, 1.8f,  9.0f,  3.0f, 1.1f, 110, 231, 183, 0.76f },
        { 195.0f, 40.0f, 0.0f,  7.0f,  8.0f, 1.7f,  16, 185, 129, 0.65f },
        /* 丛 5：最右侧低矮点缀 */
        { 212.0f, 48.0f, 1.8f,  8.0f, -4.0f, 2.6f,  45, 212, 191, 0.70f },
        { 220.0f, 60.0f, 2.0f,  9.5f,  2.0f, 3.2f,  52, 211, 153, 0.78f },
        { 228.0f, 32.0f, 0.0f,  6.0f,  5.0f, 3.8f, 110, 231, 183, 0.62f },
    };

    for (int i = 0; i < NUM_PLANTS; i++) {
        s_plants[i] = (plant_blade_t){
            .root_x = k_plant_defs[i].x,
            .root_y = sand_surface_y(k_plant_defs[i].x) + 1.0f,
            .height = k_plant_defs[i].h,
            .width = k_plant_defs[i].w,
            .sway_amp = k_plant_defs[i].sway,
            .lean = k_plant_defs[i].lean,
            .phase = k_plant_defs[i].phase,
            .r = k_plant_defs[i].r,
            .g = k_plant_defs[i].g,
            .b = k_plant_defs[i].b,
            .alpha = k_plant_defs[i].alpha,
        };
    }

    /* 3. 生成沙壤表面随机细沙粒 */
    for (int i = 0; i < NUM_SAND_DOTS; i++) {
        int x = (int)rand_range(4.0f, LCD_WIDTH - 4.0f);
        int sy = (int)lroundf(sand_surface_y((float)x));
        s_sand_dots[i] = (sand_dot_t){
            .x = x,
            .y = sy + (int)rand_range(3.0f, 26.0f),
            .r = (uint8_t)rand_range(175.0f, 224.0f),
            .g = (uint8_t)rand_range(148.0f, 195.0f),
            .b = (uint8_t)rand_range(105.0f, 145.0f),
            .alpha = rand_range(0.28f, 0.65f),
        };
    }

    /* 4. 初始化两条 3D 立体明暗小鱼（碰撞边界时先转身露出正面鱼头鱼嘴再甩尾） */
    s_fish[0] = (fish_side_t){
        .x = 70.0f,
        .y = 140.0f,
        .vx = 38.0f,
        .target_dir = 1.0f,
        .yaw = 0.0f,
        .seg_yaw = { 0 },
        .base_speed = FISH0_BASE_SPEED,
        .length = 36.0f,
        .height = 9.2f,
        .thickness = 5.4f,
        .phase = 0.0f,
        .bob_y = 136.0f,
        .bob_timer = 3.0f,
        .pitch = 0.0f,
        /* ===== 红色小鱼配色（RGB 三通道，取值 0~255）=====
         * body_* : 鱼身主色。绘制时该颜色会按明暗系数缩放：
         *          顶部受光 ×1.18、中部 ×0.75 / ×0.26、底部背光 ×0.10，
         *          因此主色要选饱和度高的正红，缩放后才仍有明显红色层次。
         * fin_*  : 背鳍 / 腹鳍 / 尾鳍 / 鱼脸轮廓 / 高光线颜色，
         *          取比主色更亮的浅粉红，使红色鱼身保留通透的立体高光。
         * 换色方法：只改下面 6 个数值即可，绘制代码无需改动。
         *          例如改回青蓝色 = body(72,219,251) / fin(186,246,255)。
         */
        .body_r = 232, .body_g = 44, .body_b = 58,   /* 鱼身主色：正红（原青蓝 72,219,251） */
        .fin_r = 255, .fin_g = 150, .fin_b = 145,    /* 鳍与高光：浅粉红（原浅青 186,246,255） */
    };

    /* 替换原黄色小鱼位置：初始化金琥珀色海马（游来游去 + 上下沉浮） */
    s_seahorse = (seahorse_t){
        .x = 172.0f,
        .y = 112.0f,
        .vx = -16.0f,
        .facing = -1.0f,
        .base_speed = 18.0f,
        .bob_y = 114.0f,
        .bob_timer = 2.6f,
        .bob_phase = 0.8f,
        .fin_phase = 0.0f,
        .tail_phase = 0.4f,
    };

    /* 第三条小鱼：参考图片的小丑鱼（圆润体态 + 亮橙色 + 三道黑边白纹 + 黑边圆尾） */
    s_fish[2] = (fish_side_t){
        .x = 126.0f,
        .y = 166.0f,
        .vx = 34.0f,
        .target_dir = 1.0f,
        .yaw = 0.0f,
        .seg_yaw = { 0 },
        .base_speed = CLOWN_BASE_SPEED,
        .length = 32.0f,
        .height = 10.2f,
        .thickness = 5.8f,
        .phase = 1.1f,
        .bob_y = 160.0f,
        .bob_timer = 3.2f,
        .pitch = 0.0f,
        .is_clownfish = true,
        .body_r = 255, .body_g = 118, .body_b = 10,
        .fin_r  = 255, .fin_g  = 170, .fin_b  = 35,
    };

    /* 5. 初始化侧视 3D 翻身蝠鲼（在中上层水体缓慢展翅滑翔） */
    s_ray = (manta_side_t){
        .x = 92.0f,
        .y = 78.0f,
        .vx = 24.0f,
        .target_dir = 1.0f,
        .yaw = 0.0f,
        .base_speed = MANTA_BASE_SPEED,
        .pitch = 0.0f,
        .target_y = 72.0f,
        .y_timer = 4.0f,
        .wing_span = 27.0f,
        .tail_len = 28.0f,
        .phase = 0.5f,
        .rolling = false,
        .roll_progress = 0.0f,
        .roll_duration = 2.8f,
        .roll_dir = 1.0f,
        .roll_angle = 0.0f,
        .roll_cooldown = 2.8f,
        .dorsal_r = 232, .dorsal_g = 228, .dorsal_b = 255,
        .ventral_r = 166, .ventral_g = 164, .ventral_b = 156, /* 腹部：柔和偏暗的浅乳白色 */
        .detail_r = 216, .detail_g = 210, .detail_b = 255,
    };

    /* 6. 初始化浅乳白色透明伸缩水母（斜向推进游动） */
    s_jelly = (jellyfish_t){
        .x = 186.0f,
        .y = 92.0f,
        .vx = -22.0f,
        .vy = 6.0f,
        .tilt = -0.72f,
        .target_tilt = -0.72f,
        .wander_timer = 3.5f,
        .phase = 0.0f,
        .bell_r = 242, .bell_g = 240, .bell_b = 232,  /* 浅乳白色伞盖 */
        .inner_r = 250, .inner_g = 248, .inner_b = 242,/* 柔白口腕触手 */
    };

    /* 7. 初始化上升气泡 */
    for (int i = 0; i < NUM_BUBBLES; i++) {
        float bx = rand_range(16.0f, LCD_WIDTH - 16.0f);
        s_bubbles[i] = (bubble_t){
            .x = bx,
            .y = rand_range(24.0f, sand_surface_y(bx) - 10.0f),
            .vy = rand_range(14.0f, 26.0f),
            .sway_phase = rand_range(0.0f, 2.0f * M_PI),
            .radius = (i % 2) + 1,
        };
    }

    /* 8. 初始化漂浮微粒（浮游物） */
    for (int i = 0; i < NUM_PLANKTON; i++) {
        float px = rand_range(6.0f, LCD_WIDTH - 6.0f);
        s_plankton[i] = (plankton_t){
            .x = px,
            .y = rand_range(20.0f, sand_surface_y(px) - 12.0f),
            .vx = rand_range(3.0f, 7.5f) * ((i % 2 == 0) ? 1.0f : -1.0f),
            .vy = rand_range(-2.2f, 1.8f),
            .phase = rand_range(0.0f, 2.0f * M_PI),
        };
    }

    /* 9. 预烘焙静态背景（水体渐变 + 丁达尔光束 + 远景礁石 + 沙壤底床 + 鹅卵石），避免每帧重复计算 */
    if (s_static_bg == NULL) {
        s_static_bg = heap_caps_malloc((size_t)LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t), MALLOC_CAP_8BIT);
    }
    if (s_static_bg != NULL) {
        for (int y = 0; y < LCD_HEIGHT; y++) {
            uint16_t c = s_bg_lut[y];
            uint32_t packed = ((uint32_t)c << 16) | c;
            uint32_t *row32 = (uint32_t *)(s_static_bg + y * LCD_WIDTH);
            for (int x = 0; x < LCD_WIDTH / 2; x++) {
                row32[x] = packed;
            }
        }
        draw_static_light_rays(s_static_bg);
        draw_static_rocks_and_pebbles(s_static_bg);
        draw_sandbed(s_static_bg);
        draw_static_rocks_and_pebbles(s_static_bg);
    }
}

/** 动态检测 5 个生物重叠：仅在刚进入重叠时随机决定谁在顶层（无闪烁 Z 排序） */
static void update_layer_order(void)
{
    static const float k_thresh[10] = {
        48.0f, 48.0f, 60.0f, 44.0f, /* (0,1) (0,2) (0,3) (0,4) */
        48.0f, 56.0f, 44.0f,        /* (1,2) (1,3) (1,4) */
        56.0f, 44.0f,               /* (2,3) (2,4) */
        54.0f                       /* (3,4) */
    };
    static const int k_a[10] = { 0, 0, 0, 0, 1, 1, 1, 2, 2, 3 };
    static const int k_b[10] = { 1, 2, 3, 4, 2, 3, 4, 3, 4, 4 };

    float cx[5] = { s_fish[0].x, s_seahorse.x, s_fish[2].x, s_ray.x, s_jelly.x };
    float cy[5] = { s_fish[0].y, s_seahorse.y, s_fish[2].y, s_ray.y, s_jelly.y };

    for (int p = 0; p < 10; p++) {
        int a = k_a[p];
        int b = k_b[p];
        float dx = cx[a] - cx[b];
        float dy = cy[a] - cy[b];
        bool now_overlap = (dx * dx + dy * dy) < (k_thresh[p] * k_thresh[p]);

        if (now_overlap && !s_pair_overlap[p]) {
            if (rand() % 2 == 0) {
                int ia = -1, ib = -1;
                for (int i = 0; i < 5; i++) {
                    if (s_layer_order[i] == a) ia = i;
                    if (s_layer_order[i] == b) ib = i;
                }
                if (ia >= 0 && ib >= 0) {
                    int tmp = s_layer_order[ia];
                    s_layer_order[ia] = s_layer_order[ib];
                    s_layer_order[ib] = tmp;
                }
            }
        }
        s_pair_overlap[p] = now_overlap;
    }
}

void fish_anim_update_and_render(uint16_t *fb, float dt_sec)
{
    if (dt_sec > 0.05f) {
        dt_sec = 0.05f;
    }
    s_time += dt_sec;
    s_clock_sec += dt_sec;

    update_fish_side(&s_fish[0], dt_sec);
    update_seahorse(&s_seahorse, dt_sec);
    update_fish_side(&s_fish[2], dt_sec);
    update_manta_side(&s_ray, dt_sec);
    update_jellyfish(&s_jelly, dt_sec);
    update_layer_order();

    clear_water_bg(fb);
    draw_water_surface(fb);
    draw_bg_clock(fb);      /* 背景隐约水印时钟（位于生物与水草之后） */
    if (s_static_bg == NULL) {
        draw_static_light_rays(fb);
        draw_sandbed(fb);
        draw_static_rocks_and_pebbles(fb);
    }
    update_and_draw_plankton(fb, dt_sec);
    draw_seaweed(fb, true); /* 后景柔和草丛（位于鱼群后方，拉开景深） */
    update_and_draw_bubbles(fb, dt_sec);

    /* 按动态图层顺序从底到顶绘制（先画的被后画的实心遮挡；水母半透明可隐约透视） */
    for (int i = 0; i < 5; i++) {
        int id = s_layer_order[i];
        if (id == 0) {
            draw_fish_side(fb, &s_fish[0]);
        } else if (id == 1) {
            draw_seahorse(fb, &s_seahorse);
        } else if (id == 2) {
            draw_fish_side(fb, &s_fish[2]);
        } else if (id == 3) {
            draw_manta_side(fb, &s_ray);
        } else {
            draw_jellyfish(fb, &s_jelly);
        }
    }

    /* 前景主草丛保持在图层第一层（最前景） */
    draw_seaweed(fb, false);
}
