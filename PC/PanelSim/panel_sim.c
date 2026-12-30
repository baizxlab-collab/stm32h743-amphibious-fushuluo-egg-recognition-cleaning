/* Host-only HAL for the touch preview. No serial, GPIO or network access. */
#include "main.h"
#include "panel.h"
#include "camera.h"
#include "robot_tasks.h"
#include <string.h>

#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API
#endif
uint16_t panel_pixels[PANEL_WIDTH * PANEL_HEIGHT];
static uint32_t ticks, pending;
static int px, py;
static RobotStatus model;
static uint8_t photo[262144];
static uint32_t photo_size;
static bool prepared;

bool Panel_Begin(void) { return true; }
bool Touch_Init(void) { return true; }
void Panel_Light(void) { prepared = true; }
uint32_t HAL_GetTick(void) { return ticks; }
bool Touch_Sample(uint16_t *x, uint16_t *y)
{
    if (px < 0 || py < 0 || px >= PANEL_WIDTH || py >= PANEL_HEIGHT) return false;
    *x = (uint16_t)px;
    *y = (uint16_t)py;
    return true;
}
uint32_t Camera_Preview(const uint8_t **bytes)
{
    *bytes = photo;
    return photo_size;
}
void Camera_ReleasePreview(void) { photo_size = 0; }
bool Robot_Post(Protocol_Cmd cmd, uint16_t value)
{
    if (!Robot_CanValue(&model, cmd, value)) return false;
    if (pending && cmd != CMD_HALT) return false;
    pending = ((uint32_t)cmd << 16) | value;
    return true;
}

API const uint16_t *panel_frame(void) { return prepared ? panel_pixels : NULL; }
API void panel_photo(const uint8_t *bytes, uint32_t size)
{
    if (size && size <= sizeof photo && bytes)
    {
        memcpy(photo, bytes, size);
        photo_size = size;
    }
}

/* The small fixed-width vector matches FIELDS in touchscreen.py. Derive all
 * home flags from the state byte, just like real firmware. */
API uint32_t panel_tick(uint32_t now, int x, int y, const int32_t *v, unsigned count)
{
    if (!v || count != 14 || v[0] < IDLE || v[0] > FAULT || v[4] < 0 ||
        v[4] > HOME_RELEASE_SETTLE || v[8] < 0 || v[8] > CAMERA_FAILED) return 0;
    ticks = now;
    px = x;
    py = y;
    HomeState h = (HomeState)v[4];
    model = (RobotStatus){.mode = (Mode)v[0], .distance_mm = (uint16_t)v[1],
                          .request.left = (int16_t)v[2], .light = v[3], .home_state = h,
                          .homed = h == HOME_DONE, .home_fault = h == HOME_FAULT,
                          .homing = h == HOME_SEEK || h == HOME_SETTLE || h == HOME_RELEASE ||
                                    h == HOME_RELEASE_SETTLE,
                          .home_elapsed_ms = (uint32_t)v[5], .hall = v[6],
                          .home_error = (HomeError)v[7], .upload_state = (uint8_t)v[8],
                          .disinfection = v[9], .run_blocked = v[10], .target = v[11],
                          .capture_id = (uint32_t)v[12], .link = (ZdtResult)v[13],
                          .output_enabled = true, .disinfection_capable = true, .key1 = true};
    pending = 0;
    Robot_Render(&model);
    return pending;
}
