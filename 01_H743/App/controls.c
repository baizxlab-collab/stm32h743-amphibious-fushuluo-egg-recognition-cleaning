#include "robot_tasks.h"
#include "camera.h"

/* Recheck at dequeue. A displayed toggle refers to the opposite of the last
 * known state, whereas a wire command always carries an explicit value. */
bool Robot_CanValue(const RobotStatus *s, Protocol_Cmd cmd, uint16_t value)
{
    if (cmd == CMD_HALT) return value == 0;
    if (cmd == CMD_DISINFECT_SET && !value) return true;
    if (cmd == CMD_RESET)
        return !value && !s->homing && (s->mode == HALTED || s->mode == FAULT);
    if (s->mode >= HALTED || s->link != ZDT_OK) return false;
    if (cmd == CMD_STOP) return !value;
    if (s->homing) return false;
    if (cmd == CMD_LED_SET) return value <= 1 && s->mode == IDLE;
    if (s->disinfection ||
        (s->upload_state >= CAMERA_RECEIVING && s->upload_state <= CAMERA_UPLOADING))
        return false;
    if (cmd == CMD_HOME) return !value && s->mode == IDLE && s->output_enabled;
    if (s->home_fault) return false;
    bool referenced = s->homed && s->home_state == HOME_DONE;
    if (cmd == CMD_SNAPSHOT)
        return !value && s->mode == IDLE && (referenced || !s->output_enabled);
    if (!s->output_enabled || !referenced) return false;
    if (cmd == CMD_DISINFECT_SET)
        return value == 1 && s->disinfection_capable && s->mode == IDLE && s->key1 &&
               s->distance_mm > STOP_DISTANCE_MM;
    return cmd == CMD_RUN && value && value <= 60 && !s->run_blocked &&
           s->distance_mm > (s->mode == IDLE ? STOP_DISTANCE_MM : CRITICAL_DISTANCE_MM);
}

bool Robot_Can(const RobotStatus *s, Protocol_Cmd cmd)
{
    return Robot_CanValue(s, cmd, cmd == CMD_RUN ? 20 :
                                  cmd == CMD_DISINFECT_SET ? !s->disinfection : 0);
}
