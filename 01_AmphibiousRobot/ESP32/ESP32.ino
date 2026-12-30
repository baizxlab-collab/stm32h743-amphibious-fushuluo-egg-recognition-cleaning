/* Arduino-ESP32, UART2 RX16 <- H743 PC12, TX17 -> PD2. 3.3 V common ground.
 * Put Wi-Fi, server certificate and device token in a private local_config.h.
 * No modem/image credentials on this bridge. */
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#if __has_include("local_config.h")
#include "local_config.h"
#else
#define NET_SSID ""
#define NET_PASSWORD ""
#define SERVER_URL "https://station.example.invalid/v1/exchange"
#define DEVICE_TOKEN ""
#define ROOT_CA ""
#endif
static HardwareSerial board(2);
static char line[448]; // same bound as Network_Poll and the PC serial reader
static unsigned used;
static WiFiClientSecure tls;
static HTTPClient http;
static bool session;
static uint32_t reconnect;
static void exchange()
{
    // Reuse TLS rather than paying a handshake on every 200 ms report.
    if (!session)
    {
        tls.setCACert(ROOT_CA);
        http.setReuse(true);
        http.setConnectTimeout(1400);
        http.setTimeout(1300);
        session = http.begin(tls, SERVER_URL);
        if (!session) return;
    }
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Authorization", String("Bearer ") + DEVICE_TOKEN);
    unsigned long started = millis();
    int code = http.POST((uint8_t *)line, used);
    if (code == 200 && http.getSize() == 0) return;
    if (code == 200 && http.getSize() == 8)
    {
        uint8_t reply[8];
        auto *stream = http.getStreamPtr();
        if (stream && stream->readBytes(reply, 8) == 8)
        {
            bool cut = reply[2] == 0x10 || reply[2] == 0x15 ||
                       (reply[2] == 0x16 && !reply[4] && !reply[5]);
            if (cut || millis() - started < 400) board.write(reply, 8);
            return;
        }
    }
    // Never retry a POST or a possibly consumed movement command.
    http.end();
    tls.stop();
    session = false;
}
void setup()
{
    board.setRxBufferSize(2048);
    board.begin(115200, SERIAL_8N1, 16, 17);
    if (NET_SSID[0])
    {
        WiFi.mode(WIFI_STA);
        WiFi.begin(NET_SSID, NET_PASSWORD);
        configTime(0, 0, "pool.ntp.org");
    }
}
void loop()
{
    if (session && WiFi.status() != WL_CONNECTED)
    {
        http.end();
        tls.stop();
        session = false;
    }
    if (WiFi.status() != WL_CONNECTED && NET_SSID[0] && millis() - reconnect > 15000)
    {
        reconnect = millis();
        WiFi.reconnect();
    }
    while (board.available())
    {
        int c = board.read();
        if (c == '{') used = 0;
        if (c == '\n')
        {
            if (used && line[0] == '{' && line[used - 1] == '}' && board.available() < 2 &&
                WiFi.status() == WL_CONNECTED && ROOT_CA[0] && strlen(DEVICE_TOKEN) >= 24)
                exchange();
            used = 0;
        }
        else if (c >= 32 && used < sizeof line - 1)
            line[used++] = (char)c;
    }
    delay(2);
}
