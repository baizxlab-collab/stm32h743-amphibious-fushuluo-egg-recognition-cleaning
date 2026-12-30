#pragma once
#include "zdt_motor.h"

/* A single digital Hall switch references yaw only. Values are on the wire. */
typedef enum
{
    HOME_REQUIRED,
    HOME_SEEK,
    HOME_SETTLE,
    HOME_DONE,
    HOME_FAULT,
    HOME_RELEASE,
    HOME_RELEASE_SETTLE
} HomeState;
typedef enum
{
    HOME_OK,
    HOME_TIMEOUT,
    HOME_STUCK,
    HOME_UNSTABLE,
    HOME_DRIVER,
    HOME_ABORTED
} HomeError;

typedef struct
{
    bool (*hall)(void);
    ZdtResult (*move)(bool backoff); /* bounded relative command, issued once */
    ZdtResult (*stop)(void);
    ZdtResult (*zero)(void);
} HomeIo;

typedef struct
{
    HomeIo io;
    HomeState state;
    HomeError error;
    ZdtResult link;
    uint32_t start, edge, elapsed;
} GimbalHome;

bool GimbalHome_Active(const GimbalHome *h);
void GimbalHome_Start(GimbalHome *h, uint32_t now);
void GimbalHome_Abort(GimbalHome *h, uint32_t now);
void GimbalHome_Tick(GimbalHome *h, uint32_t now);
