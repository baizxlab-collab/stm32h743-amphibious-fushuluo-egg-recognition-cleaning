#include "motion.h"
#include "protocol.h"
#include <stdlib.h>
#include <string.h>

bool Vision_Feed(VisionStream *s, uint8_t byte, Point *out)
{
    if (!s->used && byte != 0xA5) return false;
    if (s->used == 1 && byte != 0x5A)
    {
        s->used = byte == 0xA5;
        return false;
    }
    uint8_t *b = s->buf;
    b[s->used++] = byte;
    if (s->used < 8) return false;
    s->used = 0;
    if (Protocol_Crc16(b, 6) != (uint16_t)(b[6] | (b[7] << 8)))
    {
        for (unsigned i = 1; i < 8; ++i)
        {
            if (b[i] == 0xA5 && (i == 7 || b[i + 1] == 0x5A))
            {
                s->used = 8 - i;
                memmove(b, b + i, s->used);
                break;
            }
        }
        return false;
    }
    unsigned x = b[2] | (b[3] << 8), y = b[4] | (b[5] << 8);
    if (x == 65535 && y == 65535)
        *out = (Point){-1, -1};
    else if (x < IMAGE_W && y < IMAGE_H)
        *out = (Point){x, y};
    else
        return false;
    return true;
}

void Motion_Stop(Motion *m, Mode reason) { *m = (Motion){.mode = reason}; }

void Motion_Run(Motion *m, uint16_t rpm, uint32_t now)
{
    if (m->mode == HALTED || m->mode == FAULT || !rpm || rpm > 60) return;
    if (m->speed && now - m->renewed >= COMMAND_LEASE_MS)
    {
        Motion_Stop(m, HALTED);
        return;
    }
    m->speed = rpm;
    m->renewed = now;
    if (m->mode == IDLE) m->mode = CRUISE;
}

static int limit(int x, int max) { return x > max ? max : x < -max ? -max : x; }

static int axis(int err, int prev)
{
    if (abs(err) <= DEADBAND_PX) return 0;
    int desired = limit(err / (abs(err) > 40 ? 2 : 4), STEP_LIMIT);
    if (desired * prev < 0) prev = 0;
    return prev + limit(desired - prev, STEP_SLEW);
}

static bool apart(Point a, Point b, int bound)
{
    return abs(a.x - b.x) > bound || abs(a.y - b.y) > bound;
}

static Point correction(Motion *m, Point p)
{
    if (m->seen && apart(p, m->filtered, JUMP_PX))
    {
        if (!m->pending || apart(m->candidate, p, CONFIRM_PX))
        {
            m->pending = true;
            m->candidate = p;
            m->stable = 0;
            m->previous_step = (Point){0};
            return (Point){0};
        }
        m->seen = false; /* 连续两帧确认新位置，重新建立滤波初值 */
    }
    m->pending = false;
    if (!m->seen)
        m->filtered = p;
    else
    {
        m->filtered.x = (2 * m->filtered.x + p.x + 1) / 3;
        m->filtered.y = (2 * m->filtered.y + p.y + 1) / 3;
    }
    m->seen = true;
    int x = m->filtered.x - IMAGE_W / 2, y = m->filtered.y - IMAGE_H / 2;
    Point step = {axis(x, m->previous_step.x), axis(y, m->previous_step.y)};
    if (step.x || step.y)
        m->stable = 0;
    else if (m->stable < 3)
        ++m->stable;
    m->previous_step = step;
    return step;
}

Setpoint Motion_Tick(Motion *m, uint32_t now, uint16_t range_mm, const Point *fresh)
{
    Setpoint out = {0};
    if (!m->speed) return out;
    if ((uint32_t)(now - m->renewed) >= COMMAND_LEASE_MS || range_mm <= CRITICAL_DISTANCE_MM)
    {
        Motion_Stop(m, HALTED);
        return out;
    }
    if (m->mode == AVOID)
    {
        if ((uint32_t)(now - m->turn_start) < TURN_MS)
        {
            out.left = m->speed;
            out.right = -out.left;
            return out;
        }
        if (range_mm < RESUME_DISTANCE_MM)
        {
            Motion_Stop(m, HALTED);
            return out;
        }
        m->mode = CRUISE;
    }
    if (range_mm <= STOP_DISTANCE_MM)
    {
        m->turn_start = now;
        m->mode = AVOID;
        m->seen = m->pending = false;
        m->stable = 0;
        m->previous_step = (Point){0};
        return out; /* 先停，再转 */
    }
    if (m->seen && (uint32_t)(now - m->last_seen) >= VISION_AGE_MS)
    {
        m->seen = m->pending = false;
        m->stable = 0;
        m->previous_step = (Point){0};
    }
    if (fresh && fresh->x >= 0 && fresh->y >= 0 && fresh->x < IMAGE_W && fresh->y < IMAGE_H)
    {
        m->last_seen = now;
        out.step = correction(m, *fresh);
        m->mode = m->stable >= 3 ? HOLD : TRACK;
        return out;
    }
    if (m->mode == TRACK || m->mode == HOLD)
    {
        if (!fresh && (uint32_t)(now - m->last_seen) < VISION_AGE_MS) return out;
        m->seen = m->pending = false;
        m->previous_step = (Point){0};
        m->stable = 0;
        m->mode = CRUISE;
        return out;
    }
    out.left = out.right = m->speed;
    return out;
}
