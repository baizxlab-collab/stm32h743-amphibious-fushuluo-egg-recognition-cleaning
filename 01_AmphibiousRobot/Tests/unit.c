#include "protocol_parser.h"
#include "ring_buffer.h"
#include "motion.h"
#include "zdt_motor.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static unsigned calls;
static int bad;
static uint8_t frame[16];
static ZdtResult mock(void *ctx, const uint8_t *cmd, size_t n, uint8_t *reply, size_t len)
{
    (void)ctx;
    calls++;
    memcpy(frame, cmd, n);
    assert(cmd[0] == 1 && cmd[n - 1] == 0x6b);
    if (bad == 1) return ZDT_TIMEOUT;
    reply[0] = bad == 2 ? 2 : cmd[0];
    reply[1] = bad == 3 ? 1 : cmd[1];
    reply[2] = bad == 4 ? 0xe2 : 2;
    reply[len - 1] = bad == 5 ? 0 : 0x6b;
    if (len == 8)
    {
        reply[2] = 1;
        reply[3] = 0;
        reply[4] = 1;
        reply[5] = 2;
        reply[6] = 3;
    }
    return ZDT_OK;
}
static void crc(uint8_t *x)
{
    uint16_t c = Protocol_Crc16(x, 6);
    x[6] = (uint8_t)c;
    x[7] = c >> 8;
}
int main(void)
{
    ZdtMotor m = {mock, NULL, 1};
    assert(Zdt_Enable(&m, 1) == ZDT_OK &&
           !memcmp(frame, (uint8_t[]){1, 0xf3, 0xab, 1, 0, 0x6b}, 6));
    assert(Zdt_Speed(&m, -300, 10) == ZDT_OK &&
           !memcmp(frame, (uint8_t[]){1, 0xf6, 1, 1, 44, 10, 0, 0x6b}, 8));
    assert(Zdt_Relative(&m, -0x01020304, 30, 10) == ZDT_OK &&
           !memcmp(frame, (uint8_t[]){1, 0xfd, 1, 0, 30, 10, 1, 2, 3, 4, 0, 0, 0x6b}, 13));
    int32_t v;
    assert(Zdt_Position(&m, &v) == ZDT_OK && v == -0x010203);
    assert(Zdt_Stop(&m) == ZDT_OK && !memcmp(frame, (uint8_t[]){1, 0xfe, 0x98, 0, 0x6b}, 5));
    assert(Zdt_ResetPositionToZero(&m) == ZDT_OK &&
           !memcmp(frame, (uint8_t[]){1, 0x0a, 0x6d, 0x6b}, 4));
    bad = 1;
    calls = 0;
    assert(Zdt_Relative(&m, 100, 30, 10) == ZDT_TIMEOUT && calls == 1);
    bad = 2;
    assert(Zdt_Stop(&m) == ZDT_FRAME);
    bad = 3;
    assert(Zdt_Stop(&m) == ZDT_FRAME);
    bad = 4;
    assert(Zdt_Stop(&m) == ZDT_REJECT);
    bad = 5;
    assert(Zdt_Stop(&m) == ZDT_FRAME);
    assert(Zdt_Relative(&m, 0, 30, 10) == ZDT_ARGUMENT);
    puts("PASS Emm V5 frames / timeout without replay / ACK / position");
    ProtocolParser parser = {0};
    ProtocolMessage msg;
    RingBuffer r = {0};
    assert(Protocol_Crc16((uint8_t *)"123456789", 9) == 0x4b37);
    for (int i = 0; i < 512; i++)
        assert(Ring_Put(&r, i));
    assert(!Ring_Put(&r, 1));
    uint8_t b;
    for (int i = 0; i < 512; i++)
        assert(Ring_Get(&r, &b) && b == (uint8_t)i);
    assert(!Ring_Get(&r, &b));
    uint8_t run[] = {0xaa, 0x55, CMD_RUN, 0, 20, 0, 0, 0};
    crc(run);
    for (int i = 0; i < 3; i++)
        assert(!Protocol_Feed(&parser, run[i], &msg));
    for (int i = 0; i < 8; i++)
        assert(Protocol_Feed(&parser, run[i], &msg) == (i == 7));
    assert(msg.cmd == CMD_RUN && msg.value == 20);
    run[4] = 61;
    crc(run);
    for (int i = 0; i < 8; i++)
        assert(!Protocol_Feed(&parser, run[i], &msg));
    assert(parser.invalid == 1);
    uint8_t home[] = {0xaa, 0x55, CMD_HOME, 0, 0, 0, 0, 0};
    crc(home);
    for (int i = 0; i < 8; i++)
        assert(Protocol_Feed(&parser, home[i], &msg) == (i == 7));
    assert(msg.cmd == CMD_HOME && msg.value == 0);
    uint8_t normal_stop[] = {0xaa, 0x55, CMD_STOP, 0, 0, 0, 0, 0};
    crc(normal_stop);
    for (int i = 0; i < 8; i++)
        assert(Protocol_Feed(&parser, normal_stop[i], &msg) == (i == 7));
    assert(msg.cmd == CMD_STOP && msg.value == 0);
    uint8_t disinfect[] = {0xaa, 0x55, CMD_DISINFECT_SET, 0, 1, 0, 0, 0};
    crc(disinfect);
    for (int i = 0; i < 8; i++)
        assert(Protocol_Feed(&parser, disinfect[i], &msg) == (i == 7));
    assert(msg.cmd == CMD_DISINFECT_SET && msg.value == 1);
    puts("PASS CRC / command range / ring wrap / stream resync");
    Point p;
    VisionStream stream = {0};
    uint8_t a[] = {0xa5, 0x5a, 160, 0, 120, 0, 0, 0};
    crc(a);
    for (int i = 0; i < 8; i++)
        assert(Vision_Feed(&stream, a[i], &p) == (i == 7));
    assert(p.x == 160 && p.y == 120);
    a[3] = 2;
    for (int i = 0; i < 8; i++)
        assert(!Vision_Feed(&stream, a[i], &p));
    crc(a);
    for (int i = 0; i < 8; i++)
        assert(!Vision_Feed(&stream, a[i], &p));
    Motion t = {0};
    Motion_Run(&t, 30, 0);
    Setpoint s = Motion_Tick(&t, 1, 400, NULL);
    assert(s.left == 30 && s.right == 30);
    for (int i = 0; i < 3; i++)
        Motion_Tick(&t, i + 2, 400, &p);
    assert(t.mode == HOLD);
    p.x = 290;
    s = Motion_Tick(&t, 10, 400, &p);
    assert(s.step.x == 0 && t.pending);
    s = Motion_Tick(&t, 20, 400, &p);
    assert(s.step.x == 6 && t.mode == TRACK);
    s = Motion_Tick(&t, 30, 400, NULL);
    assert(s.step.x == 0 && s.left == 0);
    s = Motion_Tick(&t, 335, 400, NULL);
    assert(t.mode == CRUISE && s.left == 0);
    s = Motion_Tick(&t, 340, 180, NULL);
    assert(t.mode == AVOID && s.left == 0);
    s = Motion_Tick(&t, 350, 180, NULL);
    assert(s.left == -s.right && s.left == 30);
    s = Motion_Tick(&t, 700, 180, NULL);
    assert(t.mode == HALTED && s.left == 0);
    Motion_Run(&t, 40, 710);
    assert(t.mode == HALTED && !t.speed);
    Motion_Stop(&t, IDLE);
    Motion_Run(&t, 30, 0xffffff00u);
    s = Motion_Tick(&t, 494, 400, NULL);
    assert(t.mode == HALTED && s.left == 0);
    Motion_Stop(&t, IDLE);
    Motion_Run(&t, 30, 0);
    Motion_Run(&t, 30, 751);
    assert(t.mode == HALTED);
    Motion_Stop(&t, IDLE);
    Motion_Run(&t, 30, 0);
    Motion_Tick(&t, 1, 0, NULL);
    assert(t.mode == HALTED);
    Motion_Stop(&t, IDLE);
    Motion_Run(&t, 30, 0);
    Motion_Tick(&t, 1, 120, NULL);
    assert(t.mode == HALTED);
    Motion_Stop(&t, IDLE);
    Motion_Run(&t, 30, 0);
    Motion_Tick(&t, 1, 240, NULL);
    Motion_Tick(&t, 351, 315, NULL);
    assert(t.mode == HALTED);
    Motion_Stop(&t, IDLE);
    Motion_Run(&t, 30, 0);
    Motion_Tick(&t, 1, 240, NULL);
    s = Motion_Tick(&t, 351, 322, NULL);
    assert(t.mode == CRUISE && s.left == 30);
    puts("PASS ToF critical distance and recovery hysteresis");
    puts("PASS K230 / deadband / jump / slew / no replay / obstacle / halt / tick wrap / missing "
         "range");
}
