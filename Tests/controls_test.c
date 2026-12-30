#include "robot_tasks.h"
#include "camera.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    RobotStatus s = {
        .mode = IDLE,
        .link = ZDT_OK,
        .output_enabled = true,
        .disinfection_capable = false,
        .home_state = HOME_DONE,
        .homed = true,
        .key1 = true,
        .distance_mm = 600,
    };
    assert(!Robot_CanValue(&s, CMD_DISINFECT_SET, 1));
    s.disinfection_capable = true;
    assert(Robot_CanValue(&s, CMD_DISINFECT_SET, 1));
    s.disinfection = true;
    assert(!Robot_CanValue(&s, CMD_DISINFECT_SET, 1));
    assert(!Robot_Can(&s, CMD_RUN) && !Robot_Can(&s, CMD_HOME) && !Robot_Can(&s, CMD_SNAPSHOT));
    s.key1 = false;
    assert(!Robot_CanValue(&s, CMD_DISINFECT_SET, 1));
    assert(Robot_CanValue(&s, CMD_DISINFECT_SET, 0));
    s.disinfection = false;
    assert(!Robot_CanValue(&s, CMD_DISINFECT_SET, 1));
    s.key1 = true;
    assert(!Robot_CanValue(&s, CMD_DISINFECT_SET, 2));
    assert(!Robot_CanValue(&s, CMD_STOP, 1));
    s.distance_mm = 250;
    assert(!Robot_Can(&s, CMD_DISINFECT_SET));
    s.distance_mm = 251;
    s.upload_state = CAMERA_UPLOADING;
    assert(!Robot_Can(&s, CMD_DISINFECT_SET));
    s.upload_state = CAMERA_FREE;
    s.run_blocked = true;
    assert(!Robot_Can(&s, CMD_RUN));
    s.run_blocked = false;
    s.homing = true;
    assert(Robot_Can(&s, CMD_STOP));
    assert(!Robot_Can(&s, CMD_DISINFECT_SET));
    assert(Robot_Can(&s, CMD_HALT));
    s.homing = false;
    s.mode = CRUISE;
    assert(Robot_Can(&s, CMD_STOP));
    s.mode = HALTED;
    assert(!Robot_Can(&s, CMD_STOP));
    puts("PASS stop/disinfection safety interlocks");
    return 0;
}
