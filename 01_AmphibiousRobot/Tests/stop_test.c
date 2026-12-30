/* Exercise the actual queue and stop service without starting a scheduler.
 * HAL and motor transactions are fakes. The production state machine is not. */
#include "../01_H743/App/robot_tasks.c"
#include <stdio.h>

static bool lamp, halt_during_stop;
static ZdtResult stop_result;
static unsigned stops;

void Aux_Init(void) {}
void Aux_Off(void) { lamp = false; }
bool Aux_IsOn(void) { return lamp; }
bool Aux_IsCapable(void) { return true; }
bool Aux_SetDisinfection(bool value, uint32_t now) { (void)now; lamp = value; return true; }
void Aux_Poll(bool ok, uint32_t now) { (void)now; if (!ok) lamp = false; }
bool MotorBus_Init(void) { return true; }
ZdtResult MotorBus_Stop(void)
{
    stops++;
    if (halt_during_stop) assert(Robot_Post(CMD_HALT, 0));
    return stop_result;
}
ZdtResult MotorBus_HomeMove(bool backoff) { (void)backoff; return ZDT_OK; }
ZdtResult MotorBus_HomeStop(void) { return ZDT_OK; }
ZdtResult MotorBus_HomeZero(void) { return ZDT_OK; }
ZdtResult MotorBus_Apply(const Setpoint *s, bool active) { (void)s; (void)active; return ZDT_OK; }
void Camera_GetInfo(CameraInfo *info, uint32_t now) { (void)now; *info = (CameraInfo){0}; }
void Camera_CheckTimeout(void) {}
void Camera_Reset(void) {}
bool Camera_Request(void) { return true; }
bool Camera_Consume(uint8_t b) { (void)b; return false; }
bool Camera_Busy(void) { return false; }
void UartRx_Init(void) {}
void Robot_Render(const RobotStatus *s) { (void)s; }
void Network_Init(void) {}
void Network_Poll(const RobotStatus *s) { (void)s; }

int main(void)
{
    commands = &command_queue;
    home.io = (HomeIo){hall_active, MotorBus_HomeMove, MotorBus_HomeStop, MotorBus_HomeZero};
    home.state = HOME_DONE;
    Motion m = {0};
    ZdtResult link = ZDT_OK;
    published = status_of(&m, link, 600, ticks);
    for (int i = 0; i < 12; ++i) assert(Robot_Post(CMD_RUN, 20));
    assert(!Robot_Post(CMD_RUN, 20));
    lamp = true;
    assert(Robot_Post(CMD_DISINFECT_SET, 0));
    assert(Robot_Post(CMD_STOP, 0));  /* must outrank a simultaneous OFF */
    service_stop(&m, &link);
    assert(!lamp && !commands->count && stops == 1 && inhibit_run && m.mode == IDLE);
    published = status_of(&m, link, 600, ticks);
    assert(!Robot_Post(CMD_RUN, 20));
    ticks += COMMAND_LEASE_MS;
    inhibit_run = false;
    assert(Robot_Post(CMD_HOME, 0));
    consume(&m, &link, 600);
    assert(GimbalHome_Active(&home));
    published = status_of(&m, link, 600, ticks);
    assert(Robot_Post(CMD_STOP, 0));
    service_stop(&m, &link);
    assert(m.mode == IDLE && home.state == HOME_REQUIRED && home.io.stop);
    published = status_of(&m, link, 600, ticks);
    assert(!Robot_Post(CMD_SNAPSHOT, 0));
    assert(Robot_Post(CMD_HOME, 0));
    consume(&m, &link, 600);
    assert(GimbalHome_Active(&home));
    halt_during_stop = true;
    assert(Robot_Post(CMD_STOP, 0));
    service_stop(&m, &link);
    assert(m.mode == HALTED && home.state == HOME_FAULT && home.error == HOME_ABORTED);
    halt_during_stop = false;
    published = status_of(&m, link, 600, ticks);
    assert(!Robot_Post(CMD_STOP, 0));
    assert(Robot_Post(CMD_RESET, 0));
    consume(&m, &link, 600);
    assert(m.mode == IDLE && !m.speed && home.state == HOME_FAULT);
    published = status_of(&m, link, 600, ticks);
    assert(Robot_Post(CMD_STOP, 0));
    stop_result = ZDT_TIMEOUT;
    service_stop(&m, &link);
    assert(m.mode == FAULT && link == ZDT_TIMEOUT);
    assert(Robot_Post(CMD_HALT, 0));
    service_stop(&m, &link);
    assert(m.mode == FAULT && !lamp);
    puts("PASS firmware stop priority / full queue / homing cancel / HALT during stop / fault latch");
    return 0;
}
