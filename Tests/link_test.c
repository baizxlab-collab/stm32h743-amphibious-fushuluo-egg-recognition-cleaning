#include "link_mock.h"
#include "aux_lamp.h"
#include "camera.h"
#include "l610.h"
#include "uplink.h"
#include "tim.h"
#include <stdio.h>
#include <string.h>

bool Robot_Post(Protocol_Cmd cmd, uint16_t v)
{
    (void)cmd;
    (void)v;
    return true;
}
int main(void)
{
    Aux_Init();
#if ROBOT_DISINFECTION_OUTPUT
    assert(Aux_IsCapable());
    assert(Aux_SetDisinfection(false, 0));
    assert(!mock_duty);
    assert(Aux_SetDisinfection(true, 20));
    assert(mock_duty == 1000);
    assert(!Aux_SetDisinfection(true, 1500));
    Aux_Poll(true, 2020);
    assert(!mock_duty);
    Aux_Poll(true, 2021);
    assert(!mock_duty);
    assert(Aux_SetDisinfection(true, 2030));
    Aux_Poll(false, 2041);
    assert(!mock_duty);
    assert(Aux_SetDisinfection(true, 0xffffff00u));
    Aux_Poll(true, 0xffffff00u + 2000u);
    assert(!Aux_IsOn() && !mock_duty);
    puts("PASS MOS timer mock / 2s timeout / duplicate ON rejected / tick wrap / interlock");
#else
    assert(!Aux_IsCapable() && !Aux_SetDisinfection(true, 0) && !Aux_IsOn() && !mock_duty);
    puts("PASS default firmware cannot enable the MOS output");
#endif
    MockLink_Reset(LINK_READY);
    FILE *f = fopen("testframe.bin", "rb");
    assert(f);
    uint8_t data[60000];
    unsigned len = fread(data, 1, sizeof data, f);
    fclose(f);
    assert(len > 8);
    const unsigned size = len - 8;
    CameraInfo info;
    assert(Camera_Request());
    assert(!Camera_Request());
    link_mock.tick += CAMERA_RX_TIMEOUT_MS;
    Camera_CheckTimeout();
    Camera_GetInfo(&info, HAL_GetTick());
    assert(!Camera_Busy() && info.error == PHOTO_TIMEOUT);
    assert(Camera_Request());
    for (unsigned i = 0; i < len; i++)
        assert(Camera_Consume(data[i] ^ (i == 31)));
    Camera_GetInfo(&info, HAL_GetTick());
    assert(info.state == CAMERA_FAILED && info.error == PHOTO_JPEG);
    assert(Camera_Request());
    for (unsigned i = 0; i < len; i++) assert(Camera_Consume(data[i]));
    Camera_GetInfo(&info, HAL_GetTick());
    assert(info.state == CAMERA_READY && !Camera_Request());
    assert(!Camera_Consume(0xa5));
    Camera_ProcessUpload();
    Camera_ProcessUpload();
    Camera_GetInfo(&info, HAL_GetTick());
    assert(info.state == CAMERA_FREE && info.id && info.last_ok && info.size == size);
    assert(info.modem_error == L610_OK && link_mock.closes == 1);
    assert(link_mock.payloads == 1 + (size + 511) / 512);
    assert(!memcmp(link_mock.bytes + link_mock.size - size, data + 6, size));
    const uint8_t *view = NULL;
    assert(Camera_Preview(&view) == size && !memcmp(view, data + 6, size));
    Camera_ReleasePreview();
    assert(!Camera_Preview(&view));
    RobotStatus s = {.mode = IDLE,
                     .distance_mm = 409,
                     .homed = true,
                     .home_state = HOME_DONE,
                     .output_enabled = true,
                     .key1 = true,
                     .hall = true,
                     .capture_id = info.id,
                     .last_upload_ok = true,
                     .photo_size = size,
                     .photo_age_ms = UINT32_MAX};
    Network_Poll(&s);
    f = fopen("captured.http", "wb");
    assert(f);
    assert(fwrite(link_mock.bytes, 1, link_mock.size, f) == link_mock.size);
    fclose(f);

    MockLink_Reset(LINK_DROP_BODY);
    assert(Camera_Request());
    for (unsigned i = 0; i < len; i++) assert(Camera_Consume(data[i]));
    Camera_ProcessUpload();
    Camera_GetInfo(&info, HAL_GetTick());
    assert(info.state == CAMERA_FAILED && info.error == PHOTO_MODEM && !info.last_ok);
    assert(info.modem_error == L610_SEND_FAILED && link_mock.closes == 1);
    assert(Camera_Preview(&view) == size && !memcmp(view, data + 6, size));
    Camera_ReleasePreview();
    puts("PASS K230 timeout / bad CRC / JPEG preview / HTTP chunks / failure reporting");
    return 0;
}
