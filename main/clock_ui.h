/**
 * @file clock_ui.h
 * @brief 32x16 点阵桌面时钟 UI 渲染、按键交互与传感器定时刷新调度模块
 */

#ifndef CLOCK_UI_H_
#define CLOCK_UI_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 播放简短的开机像素动画
 */
void clock_ui_play_boot_anim(void);

/**
 * @brief 弹出临时全屏居中提示文本（Toast），持续指定毫秒后自动恢复当前视图
 *
 * @param[in] text        简短英文/数字提示（建议 <= 5 字符，如 "BRI 5"、"SYNC"、"AP ON"）
 * @param[in] duration_ms 显示时长（毫秒）
 */
void clock_ui_show_toast(const char *text, uint32_t duration_ms);

/**
 * @brief 重新应用 NVS 中的亮度、视图和氛围灯设置（供 Web 控制台修改后回调）
 */
void clock_ui_reload_config(void);

/**
 * @brief 启动点阵时钟主循环任务与 AHT20 周期采集任务
 */
void clock_ui_start(void);

#ifdef __cplusplus
}
#endif

#endif /* CLOCK_UI_H_ */
