#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Values are part of the telemetry protocol consumed by Cloud/device.py. */
enum { CAMERA_JPEG_LIMIT = 48u * 1024u, CAMERA_RX_TIMEOUT_MS = 6500u };
typedef enum
{
    CAMERA_FREE,
    CAMERA_RECEIVING,
    CAMERA_READY,
    CAMERA_UPLOADING,
    CAMERA_FAILED
} CameraUploadState;

typedef enum
{
    PHOTO_OK,
    PHOTO_TIMEOUT,
    PHOTO_JPEG,
    PHOTO_UART,
    PHOTO_CONFIG,
    PHOTO_MODEM
} CameraError;

typedef struct
{
    CameraUploadState state;
    uint32_t size, id;
    CameraError error;
    uint8_t modem_error;
    uint32_t age_ms;
    bool last_ok;
} CameraInfo;

/* MainControl owns the byte stream until the CRC-checked frame is published. */
bool Camera_Request(void);
bool Camera_Consume(uint8_t byte);
void Camera_Reset(void);
void Camera_CheckTimeout(void);
bool Camera_Busy(void);
void Camera_GetInfo(CameraInfo *info, uint32_t now);

/* The upload task owns CAMERA_READY -> CAMERA_UPLOADING -> FREE/FAILED. */
void Camera_ProcessUpload(void);

/* LVGL owns the separate preview buffer until release. */
uint32_t Camera_Preview(const uint8_t **bytes);
void Camera_ReleasePreview(void);
