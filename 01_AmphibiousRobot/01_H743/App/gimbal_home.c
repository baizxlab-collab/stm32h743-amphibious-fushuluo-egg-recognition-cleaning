#include "gimbal_home.h"
#include "robot_config.h"

bool GimbalHome_Active(const GimbalHome *h)
{
    return h->state == HOME_SEEK || h->state == HOME_SETTLE || h->state == HOME_RELEASE ||
           h->state == HOME_RELEASE_SETTLE;
}

static void fail(GimbalHome *h, HomeError error)
{
    ZdtResult stopped = h->io.stop();
    if (stopped != ZDT_OK) h->link = stopped;
    h->error = h->link == ZDT_OK ? error : HOME_DRIVER;
    h->state = HOME_FAULT;
}

static void begin_leg(GimbalHome *h, bool backoff)
{
    h->link = h->io.move(backoff);
    if (h->link != ZDT_OK)
        fail(h, HOME_DRIVER);
    else
        h->state = backoff ? HOME_RELEASE : HOME_SEEK;
}

void GimbalHome_Start(GimbalHome *h, uint32_t now)
{
    /* The caller has already stopped all four axes. Repeated HOME cannot
       restart the deadline. An asserted input at boot must release first. */
    if (GimbalHome_Active(h)) return;
    *h = (GimbalHome){.io = h->io, .start = now};
    begin_leg(h, h->io.hall());
}

void GimbalHome_Abort(GimbalHome *h, uint32_t now)
{
    if (!GimbalHome_Active(h)) return;
    h->elapsed = now - h->start;
    fail(h, HOME_ABORTED);
}

void GimbalHome_Tick(GimbalHome *h, uint32_t now)
{
    if (!GimbalHome_Active(h)) return;
    h->elapsed = now - h->start;
    bool release = h->state == HOME_RELEASE || h->state == HOME_RELEASE_SETTLE;
    if (h->elapsed >= HOME_TIMEOUT_MS || (release && h->elapsed >= HOME_RELEASE_MS))
    {
        fail(h, release ? HOME_STUCK : HOME_TIMEOUT);
        return;
    }
    bool edge = h->io.hall() != release;
    if (h->state == HOME_SEEK || h->state == HOME_RELEASE)
    {
        if (!edge) return;
        /* Stop yaw on the first sample. Never continue moving during debounce. */
        h->link = h->io.stop();
        if (h->link != ZDT_OK)
        {
            fail(h, HOME_DRIVER);
            return;
        }
        h->state = release ? HOME_RELEASE_SETTLE : HOME_SETTLE;
        h->edge = now;
        return;
    }
    if (!edge)
    {
        fail(h, HOME_UNSTABLE);
        return;
    }
    if (now - h->edge < HOME_SETTLE_MS) return;
    if (release)
    {
        begin_leg(h, false);
        return;
    }
    h->link = h->io.zero();
    if (h->link != ZDT_OK)
        fail(h, HOME_DRIVER);
    else if (!h->io.hall())
        fail(h, HOME_UNSTABLE);
    else
        h->state = HOME_DONE;
}
