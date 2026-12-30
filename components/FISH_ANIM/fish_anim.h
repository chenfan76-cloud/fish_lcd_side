/**
 * ============================================================
 * 文件名  : fish_anim.h
 * 功  能  : 240x240 LCD 侧视水草鱼缸动画引擎对外接口声明
 *           （含水体渐变、沙壤底床、随波摇晃水草、双侧视小鱼与翻身蝠鲼）
 * ============================================================
 */
#ifndef __FISH_ANIM_H_
#define __FISH_ANIM_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化侧视水缸场景（背景渐变表、沙壤颗粒、水草丛、双鱼、蝠鲼与气泡）
 */
void fish_anim_init(void);

/**
 * @brief 控制背景隐约水印时钟是否显示
 * @param visible true=显示，false=隐藏
 */
void fish_anim_set_clock_visible(bool visible);

/**
 * @brief 选择背景水印时钟字体样式
 * @param font_style 0=极简圆润无衬线, 1=古典优雅衬线, 2=发光微圆点阵, 3=极简细线七段
 */
void fish_anim_set_clock_font(int font_style);

/**
 * @brief 推进一帧动画物理状态，并将画面渲染到 240x240 RGB565 帧缓冲区
 * @param fb     240x240 RGB565 帧缓冲区首地址
 * @param dt_sec 距离上一帧的时间间隔（单位：秒）
 */
void fish_anim_update_and_render(uint16_t *fb, float dt_sec);

#ifdef __cplusplus
}
#endif

#endif /* __FISH_ANIM_H_ */
