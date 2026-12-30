#include "robot_tasks.h"
#include "camera.h"
#include <assert.h>
#include <stdio.h>

static bool hall;
static int moves, stops, zeros, reverse;
static ZdtResult move_result, stop_result, zero_result;
static bool read_hall(void)
{
    return hall;
}
static ZdtResult move(bool retreat)
{
    moves++;
    if (retreat) reverse++;
    return move_result;
}
static ZdtResult stop(void)
{
    stops++;
    return stop_result;
}
static ZdtResult zero(void)
{
    zeros++;
    return zero_result;
}

int main(void)
{
    GimbalHome h = {.io = {read_hall, move, stop, zero}};
    RobotStatus s = {.distance_mm = 400, .output_enabled = true};
    assert(!Robot_Can(&s, CMD_RUN) && Robot_Can(&s, CMD_HOME));
    GimbalHome_Start(&h, 100);
    assert(h.state == HOME_SEEK && moves == 1 && !reverse);
    GimbalHome_Start(&h, 200);
    assert(h.start == 100 && moves == 1);
    hall = true;
    GimbalHome_Tick(&h, 600);
    assert(stops == 1 && h.state == HOME_SETTLE);
    GimbalHome_Tick(&h, 679);
    assert(zeros == 0);
    GimbalHome_Tick(&h, 680);
    assert(zeros == 1 && h.state == HOME_DONE && h.elapsed == 580);

    GimbalHome_Start(&h, 1000);
    assert(h.state == HOME_RELEASE && reverse == 1);
    GimbalHome_Tick(&h, 1000 + HOME_RELEASE_MS);
    assert(h.error == HOME_STUCK && zeros == 1);
    GimbalHome_Start(&h, 2000);
    hall = false;
    GimbalHome_Tick(&h, 2100);
    assert(h.state == HOME_RELEASE_SETTLE);
    GimbalHome_Tick(&h, 2180);
    assert(h.state == HOME_SEEK && reverse == 2);
    hall = true;
    GimbalHome_Tick(&h, 2300);
    hall = false;
    GimbalHome_Tick(&h, 2305);
    assert(h.state == HOME_FAULT && h.error == HOME_UNSTABLE && zeros == 1);
    GimbalHome_Start(&h, 0xffffff00u);
    GimbalHome_Tick(&h, 0xffffff00u + HOME_TIMEOUT_MS);
    assert(h.error == HOME_TIMEOUT && h.elapsed == HOME_TIMEOUT_MS);
    GimbalHome_Start(&h, 3000);
    GimbalHome_Abort(&h, 3100);
    GimbalHome_Tick(&h, 4000);
    assert(h.error == HOME_ABORTED && h.elapsed == 100);
    move_result = ZDT_TIMEOUT;
    GimbalHome_Start(&h, 5000);
    assert(h.error == HOME_DRIVER && h.link == ZDT_TIMEOUT);
    move_result = ZDT_OK;
    GimbalHome_Start(&h, 6000);
    stop_result = ZDT_IO;
    hall = true;
    GimbalHome_Tick(&h, 6100);
    assert(h.link == ZDT_IO && h.state == HOME_FAULT && zeros == 1);
    stop_result = ZDT_OK;
    for (unsigned i = 0; i < 2; ++i)
    {
        zero_result = i ? ZDT_OK : ZDT_REJECT;
        hall = false;
        GimbalHome_Start(&h, 7000);
        hall = true;
        GimbalHome_Tick(&h, 7100);
        GimbalHome_Tick(&h, 7180);
        assert(h.state == (i ? HOME_DONE : HOME_FAULT) && h.link == zero_result);
    }
    puts("PASS yaw Hall edge / active on boot / stuck / unstable / wrap / abort / move, stop & "
         "zero failures / retry");
    s.homing = true;
    assert(!Robot_Can(&s, CMD_RESET) && !Robot_Can(&s, CMD_RUN) && !Robot_Can(&s, CMD_HOME));
    assert(!Robot_Can(&s, CMD_SNAPSHOT) && Robot_Can(&s, CMD_HALT));
    s.homing = false;
    s.home_fault = true;
    assert(!Robot_Can(&s, CMD_RUN) && Robot_Can(&s, CMD_HOME));
    s.home_fault = false;
    s.home_state = HOME_DONE;
    s.homed = true;
    assert(Robot_Can(&s, CMD_RUN) && Robot_Can(&s, CMD_SNAPSHOT));
    s.upload_state = CAMERA_UPLOADING;
    assert(!Robot_Can(&s, CMD_RUN) && !Robot_Can(&s, CMD_HOME) && !Robot_Can(&s, CMD_SNAPSHOT));
    s.upload_state = CAMERA_FREE;
    s.mode = HALTED;
    assert(Robot_Can(&s, CMD_RESET) && !Robot_Can(&s, CMD_HOME) && !Robot_Can(&s, CMD_RUN));
    s.mode = IDLE;
    s.distance_mm = 250;
    assert(!Robot_Can(&s, CMD_RUN));
    s.output_enabled = false;
    assert(!Robot_Can(&s, CMD_HOME) && Robot_Can(&s, CMD_SNAPSHOT));
    puts("PASS firmware control interlocks / halt / bench camera / range");
}
