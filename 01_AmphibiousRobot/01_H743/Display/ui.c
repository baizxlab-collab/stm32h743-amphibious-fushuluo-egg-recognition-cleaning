/* LVGL 8.3, RGB565, one owner (Task_LVGL). The host simulator builds this file too. */
#include "panel.h"
#include "preview.h"
#include "camera.h"
#include "robot_tasks.h"
#include "main.h"
#include "lvgl.h"
#include <string.h>

LV_FONT_DECLARE(panel_font)
enum { INK = 0x10393e, MUTED = 0x486568, TEAL = 0x00685d, RED = 0xb4322c,
       PAPER = 0xfafdfc, LINE = 0xd6e5e3, BRONZE = 0x95520b };
enum { KEY_RUN, KEY_STOP, KEY_HALT, KEY_RESET, KEY_HOME, KEY_AUX, KEY_LED, KEY_PHOTO, KEY_COUNT };
static const struct { Protocol_Cmd op; const char *title; } actions[KEY_COUNT] = {
    {CMD_RUN, "按住巡航"}, {CMD_STOP, "停止运行"}, {CMD_HALT, "急停"}, {CMD_RESET, "复位至待机"},
    {CMD_HOME, "云台回正"}, {CMD_DISINFECT_SET, "开启激光消杀"},
    {CMD_LED_SET, "打开指示灯"}, {CMD_SNAPSHOT, "请求抓拍"}
};
static lv_disp_draw_buf_t lines;
static lv_disp_drv_t screen;
static lv_indev_drv_t input;
static lv_obj_t *distance, *status, *speed, *note, *source, *aux, *link, *yaw, *hall, *permit;
static lv_obj_t *preview, *upload, *empty, *keys[KEY_COUNT], *labels[KEY_COUNT];
static bool touching, led, disinfecting, contact, contact_used, touch_ok;
static lv_point_t origin;
static uint32_t rejected_at;
static bool rejected;
#ifdef PANEL_HOST
static lv_color_t line_pixels[PANEL_WIDTH * 24];
static uint16_t surfaces[PREVIEW_W * PREVIEW_H * 2];
#else
/* SDRAM: framebuffer at base, line buffer +2 MiB, two photo buffers +3 MiB,
 * LVGL heap +4 MiB. All addresses must be outside the cached UART/JPEG region. */
#define line_pixels ((lv_color_t *)0xc0200000u)
#define surfaces ((uint16_t *)0xc0300000u)
#endif
static lv_img_dsc_t photo = {.header = {.cf = LV_IMG_CF_TRUE_COLOR, .w = PREVIEW_W, .h = PREVIEW_H},
                             .data_size = PREVIEW_W * PREVIEW_H * 2};

static void refresh_preview(void)
{
    const uint8_t *data;
    uint32_t length = Camera_Preview(&data);
    if (!length) return;
    uint16_t *surface = surfaces;
    if (photo.data == (uint8_t *)surface) surface += PREVIEW_W * PREVIEW_H;
    bool ok = Preview_Decode(data, length, surface);
    Camera_ReleasePreview();
    if (ok)
    {
        lv_img_cache_invalidate_src(&photo);
        photo.data = (uint8_t *)surface;
        lv_img_set_src(preview, &photo);
        lv_obj_add_flag(empty, LV_OBJ_FLAG_HIDDEN);
        lv_obj_invalidate(preview);
    }
#ifdef PANEL_HOST
    lv_label_set_text_static(source, ok ? "模拟抓拍" : "图像解码失败");
#else
    lv_label_set_text_static(source, ok ? "K230  本地预览" : "图像解码失败");
#endif
}

static void flush(lv_disp_drv_t *d, const lv_area_t *r, lv_color_t *p)
{
    int w = r->x2 - r->x1 + 1;
    for (int y = r->y1; y <= r->y2; y++)
    {
        memcpy(FRAMEBUFFER + y * PANEL_WIDTH + r->x1, p, w * sizeof(*p));
        p += w;
    }
    __DSB();
    lv_disp_flush_ready(d);
}

static void pointer(lv_indev_drv_t *d, lv_indev_data_t *p)
{
    (void)d;
    uint16_t x, y;
    if (touch_ok && Touch_Sample(&x, &y))
    {
        p->state = LV_INDEV_STATE_PRESSED;
        p->point = (lv_point_t){(lv_coord_t)x, (lv_coord_t)y};
        if (!contact)
        {
            origin = p->point;
            contact_used = false;
        }
        contact = true;
    }
    else
    {
        contact = false;
        p->state = LV_INDEV_STATE_RELEASED;
    }
}

static void action(lv_event_t *e)
{
    unsigned k = (uintptr_t)lv_event_get_user_data(e);
    lv_event_code_t event = lv_event_get_code(e);
    static uint32_t renewed;
    uint32_t now = HAL_GetTick();
    if (k == KEY_RUN && touching && (event == LV_EVENT_RELEASED || event == LV_EVENT_PRESS_LOST))
    {
        touching = false;
        Robot_Post(CMD_STOP, 0);
        return;
    }
    if (event == LV_EVENT_PRESSED)
    {
        /* Sliding off RUN stops it. Never start another task by sliding into it. */
        lv_area_t rect;
        lv_obj_get_coords(keys[k], &rect);
        if (k != KEY_HALT && k != KEY_STOP &&
            (contact_used || !_lv_area_is_point_on(&rect, &origin, 0))) return;
        contact_used = true;
    }
    else if (k != KEY_RUN || !touching || event != LV_EVENT_PRESSING || now - renewed < 200)
        return;
    uint16_t value = k == KEY_RUN ? 20 : k == KEY_LED ? !led : k == KEY_AUX ? !disinfecting : 0;
    bool accepted = Robot_Post(actions[k].op, value);
    if (k == KEY_RUN)
    {
        if (touching && !accepted) Robot_Post(CMD_STOP, 0);
        touching = accepted;
        renewed = now;
    }
    rejected = !accepted;
    rejected_at = now;
}

static void block(int x, int y, int w, int h, int radius, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(lv_scr_act());
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_radius(o, radius, 0);
}

static lv_obj_t *text(const char *s, int x, int y, uint32_t color)
{
    lv_obj_t *o = lv_label_create(lv_scr_act());
    lv_obj_set_style_text_font(o, &panel_font, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(color), 0);
    lv_label_set_text_static(o, s);
    lv_obj_set_pos(o, x, y);
    return o;
}

static void button(unsigned k)
{
    lv_obj_t *o = keys[k] = lv_btn_create(lv_scr_act());
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, 20 + (k % 4) * 249, 408 + (k / 4) * 92);
    lv_obj_set_size(o, 237, 80);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_PRESS_LOCK | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(o, 10, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    uint32_t fill = k == KEY_HALT ? RED : k == KEY_RUN ? TEAL : k == KEY_AUX ? BRONZE : PAPER;
    lv_obj_set_style_bg_color(o, lv_color_hex(fill), 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(k == KEY_HALT ? 0x90231f : INK), LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(o, lv_color_hex(0xdce6e5), LV_STATE_DISABLED);
    lv_obj_set_style_text_color(o, lv_color_hex(fill == PAPER ? INK : PAPER), 0);
    lv_obj_set_style_text_color(o, lv_color_hex(PAPER), LV_STATE_PRESSED);
    lv_obj_set_style_text_color(o, lv_color_hex(0x5c7272), LV_STATE_DISABLED);
    if (k != KEY_HALT) lv_obj_add_state(o, LV_STATE_DISABLED);
    lv_obj_add_event_cb(o, action, LV_EVENT_ALL, (void *)(uintptr_t)k);
    labels[k] = lv_label_create(o);
    lv_obj_set_style_text_font(labels[k], &panel_font, 0);
    lv_label_set_text_static(labels[k], actions[k].title);
    lv_obj_center(labels[k]);
}

static bool init_ui(void)
{
    if (!Panel_Begin()) return false;
    touch_ok = Touch_Init();
    lv_init();
    lv_disp_draw_buf_init(&lines, line_pixels, NULL, PANEL_WIDTH * 24);
    lv_disp_drv_init(&screen);
    screen.hor_res = PANEL_WIDTH;
    screen.ver_res = PANEL_HEIGHT;
    screen.flush_cb = flush;
    screen.draw_buf = &lines;
    if (!lv_disp_drv_register(&screen)) return false;
    lv_indev_drv_init(&input);
    input.type = LV_INDEV_TYPE_POINTER;
    input.read_cb = pointer;
    if (!lv_indev_drv_register(&input)) touch_ok = false;
    lv_obj_clear_flag(lv_scr_act(), LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(0xe8f1f0), 0);
    block(0, 0, PANEL_WIDTH, 64, 0, INK);
    text("水陆巡检", 26, 17, PAPER);
    block(137, 18, 1, 28, 0, 0x709799);
    text("STM32H743", 160, 17, 0xc7e5e1);
    status = text("等待数据", 415, 17, 0x99edce);
    text(touch_ok ? "触摸在线" : "触摸离线", 700, 17, touch_ok ? 0x99edce : 0xffce87);
#ifdef PANEL_HOST
    text("本机模拟", 882, 17, 0xffce87);
#else
    text(ROBOT_MOTOR_OUTPUT ? "电机使能" : "台架模式", 882, 17, 0xffce87);
#endif
    block(20, 80, 616, 312, 12, PAPER);
    text("前方距离", 44, 94, MUTED);
    text("左履带指令", 348, 94, MUTED);
    distance = text("--", 42, 128, INK);
    speed = text("--", 348, 128, INK);
    lv_obj_set_style_text_font(distance, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_font(speed, &lv_font_montserrat_48, 0);
    text("mm", 205, 149, MUTED);
    text("rpm", 477, 149, MUTED);
    block(324, 102, 1, 78, 0, LINE);
    block(44, 198, 568, 1, 0, LINE);
    yaw = text("-", 44, 210, TEAL);
    hall = text("-", 348, 210, MUTED);
    aux = text("-", 44, 252, TEAL);
    permit = text("-", 348, 252, MUTED);
    link = text("-", 44, 294, MUTED);
    block(34, 339, 588, 42, 7, 0xe5f3ef);
    note = text("-", 44, 345, TEAL);
    block(652, 80, 352, 312, 12, PAPER);
    source = text("K230  本地预览", 668, 86, INK);
    block(668, 118, PREVIEW_W, PREVIEW_H, 0, 0x092c30);
    empty = text("等待设备抓拍", 762, 224, 0xc7e5e1);
    preview = lv_img_create(lv_scr_act());
    lv_obj_set_pos(preview, 668, 118);
    upload = text("-", 668, 360, MUTED);
    for (unsigned k = 0; k < KEY_COUNT; ++k) button(k);
    lv_refr_now(NULL);
    Panel_Light();
    return true;
}

static const char *hint(const RobotStatus *s)
{
    if (!touch_ok) return "触摸离线，请检查屏幕接线";
    if (s->mode == FAULT || s->link != ZDT_OK) return "设备故障，请现场检查后复位";
    if (s->mode == HALTED) return "急停已锁定，请检查后复位";
    if (s->homing) return "水平轴回正中，停止后需要重新回正";
    if (s->home_fault) return "回正中断，请检查霍尔后重新回正";
    if (s->disinfection) return "消杀测试中，最长 2 秒，可随时关闭";
    if (s->upload_state >= CAMERA_RECEIVING && s->upload_state <= CAMERA_UPLOADING)
        return "抓拍传输中，运动和消杀已锁定";
    if (rejected) return "状态已变化，请核对后重试";
    if (!s->output_enabled) return "电机已禁用，可测试指示灯和抓拍";
    if (!s->homed) return "请先让水平云台回正";
    if (!s->distance_mm) return "测距无效，巡航和消杀已锁定";
    if (s->mode == IDLE && s->distance_mm <= STOP_DISTANCE_MM)
        return "前方距离不足，巡航和消杀已锁定";
    if (s->run_blocked) return "已停止，请松开巡航键";
    if (s->disinfection_capable && !s->key1) return "消杀测试需现场按住 KEY1";
    return "按住巡航，松开即停。急停后需复位";
}

void Robot_Render(const RobotStatus *s)
{
    static bool tried, ok;
    static uint32_t last, render;
    static const char *const names[] = {"待机", "巡航", "避障", "跟踪", "稳定", "已急停", "故障"};
    static const char *const homes[] = {"待回零", "寻找零点", "确认零点", "已回零", "回零中断",
                                        "退出磁区", "确认退出"};
    static const char *const uploads[] = {"等待抓拍", "等待 K230 图像", "图像已校验",
                                          "正在上传", "抓拍失败"};
    if (!tried)
    {
        tried = true;
        ok = init_ui();
        last = HAL_GetTick();
        render = last - 100;
    }
    if (!ok) return;
    uint32_t now = HAL_GetTick();
    lv_tick_inc(now - last);
    last = now;
    if (touching && !Robot_Can(s, CMD_RUN))
    {
        touching = false;
        if (!s->run_blocked && s->mode < HALTED) Robot_Post(CMD_STOP, 0);
    }
    if (now - render >= 100)
    {
        render = now;
        if (now - rejected_at >= 1600) rejected = false;
        if (s->distance_mm) lv_label_set_text_fmt(distance, "%u", (unsigned)s->distance_mm);
        else lv_label_set_text_static(distance, "--");
        lv_label_set_text_fmt(speed, "%d", (int)s->request.left);
        lv_label_set_text_static(status, s->homing ? "云台回正中" : names[s->mode]);
        lv_obj_set_style_text_color(status, lv_color_hex(s->mode >= HALTED ? 0xffb298 : 0x99edce), 0);
        lv_label_set_text_fmt(yaw, "水平轴   %s  %u ms", homes[s->home_state], (unsigned)s->home_elapsed_ms);
        lv_label_set_text_static(hall, s->hall ? "霍尔 PB6    低电平触发" : "霍尔 PB6    高电平释放");
        led = s->light;
        disinfecting = s->disinfection;
        lv_label_set_text_static(aux, disinfecting ? "消杀测试    进行中" :
                                 s->disinfection_capable ? "消杀测试    已关闭" : "消杀输出    未启用");
        lv_obj_set_style_text_color(aux, lv_color_hex(disinfecting ? BRONZE : TEAL), 0);
#ifdef PANEL_HOST
        lv_label_set_text_static(permit, "现场 KEY1    模拟许可");
#else
        lv_label_set_text_static(permit, s->key1 ? "现场 KEY1    已按下" : "现场 KEY1    已松开");
#endif
        lv_label_set_text_fmt(link, "指示灯   %s        视觉   %s        通信   %s",
                              led ? "开" : "关", s->target ? "已识别" : "无目标",
                              s->link == ZDT_OK ? "正常" : "异常");
        refresh_preview();
#ifdef PANEL_HOST
        if (s->upload_state == CAMERA_FREE) lv_label_set_text_fmt(upload, "模拟图像    #%u", (unsigned)s->capture_id);
#else
        if (s->last_upload_ok) lv_label_set_text_static(upload, "L610 已发送，待云端确认");
#endif
        else if (s->upload_state == CAMERA_FAILED && s->modem_error)
            lv_label_set_text_fmt(upload, "L610    错误 %u", (unsigned)s->modem_error);
        else if (s->upload_state == CAMERA_FAILED)
            lv_label_set_text_fmt(upload, "抓拍失败    错误 %u", (unsigned)s->photo_error);
        else lv_label_set_text_static(upload, uploads[s->upload_state]);
        lv_label_set_text_static(labels[KEY_LED], led ? "关闭指示灯" : actions[KEY_LED].title);
        const char *aux_title = disinfecting ? "关闭激光消杀" : actions[KEY_AUX].title;
#ifndef PANEL_HOST
        if (s->disinfection_capable) aux_title = disinfecting ? "关闭消杀测试" : "开启消杀测试";
#endif
        lv_label_set_text_static(labels[KEY_AUX], aux_title);
        for (unsigned k = 0; k < KEY_COUNT; ++k)
        {
            if (Robot_Can(s, actions[k].op)) lv_obj_clear_state(keys[k], LV_STATE_DISABLED);
            else lv_obj_add_state(keys[k], LV_STATE_DISABLED);
        }
        lv_label_set_text_static(note, hint(s));
        lv_obj_set_style_text_color(note, lv_color_hex(s->mode >= HALTED || s->home_fault ? RED : TEAL), 0);
    }
#ifdef PANEL_HOST
    /* Mouse down and up can be delivered in the same millisecond. */
    if (input.read_timer) lv_timer_ready(input.read_timer);
#endif
    lv_timer_handler();
}
