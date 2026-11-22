//+--------------------------------------------------------------------------
//
// File:        network.cpp
//
// NightDriverStrip - (c) 2018 Plummer's Software LLC.  All Rights Reserved.
//
// This file is part of the NightDriver software project.
//
//    NightDriver is free software: you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation, either version 3 of the License, or
//    (at your option) any later version.
//
//    NightDriver is distributed in the hope that it will be useful,
//    but WITHOUT ANY WARRANTY; without even the implied warranty of
//    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//    GNU General Public License for more details.
//
//    You should have received a copy of the GNU General Public License
//    along with Nightdriver.  It is normally found in copying.txt
//    If not, see <https://www.gnu.org/licenses/>.
//
// Description:
//
//    Network loop, remote control, debug loop, etc.
//
// History:     May-11-2021         Davepl      Commented
//
//---------------------------------------------------------------------------

#include "globals.h"
#include <esp_attr.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <fcntl.h>

#if ENABLE_WIFI
    #include <algorithm>
    #include <ArduinoOTA.h>
    #include <esp_wifi.h>
    #include <ESPmDNS.h>
    #include <iterator>
    #include <limits>
    #include <mutex>
    #include <nvs.h>
    #include <ping/ping_sock.h>
    #include <soc/soc_caps.h>
    #include <WiFi.h>
#elif ENABLE_ESPNOW
    #include <WiFi.h>
#endif

#include "colordata.h"
#include "colorstreamerservice.h"
#include "deviceconfig.h"
#include "effectmanager.h"
#include "ledbuffer.h"
#include "nd_network.h"

#if ENABLE_REMOTE
    #include "remotecontrol.h"
#endif

#include "socketserver.h"
#include "systemcontainer.h"
#include "taskmgr.h"
#include "values.h"
#include "webserver.h"
#include "websocketserver.h"

#if ENABLE_WIFI
    #include "byte_utils.h"
    #include "console.h"
    #include "debug_cli.h"
    #include "ledviewer.h"
    #include "ntptimeclient.h"
    #include "soundanalyzer.h"

    #if USE_HUB75
        #include "hub75gfx.h"
    #endif
#endif

namespace nd_network
{
    // Private State
    static std::atomic<bool> l_bWifiDriverReady{false};
    static std::atomic<bool> l_HasStaIp{false};

    // True while Improv owns WiFi during a provisioning attempt. Gates the
    // background reconnect loop so it doesn't race Improv on WiFi.begin /
    // WiFi.disconnect.
    static std::atomic<bool> l_ProvisioningActive{false};
    static std::atomic<int> l_LastWiFiDisconnectReason{0};

    // STA_DISCONNECTED events since boot (each failed reconnect attempt counts
    // too), and the reconnects the stall watchdog below has forced.
    static std::atomic<uint32_t> l_WiFiDisconnects{0};
    static std::atomic<uint32_t> l_WiFiStallReconnects{0};

    // millis() of the gateway's last ping reply, and whether it has ever
    // replied at all - see CheckWiFiStall.
    static std::atomic<uint32_t> l_LastGatewayReplyMs{0};
    static std::atomic<bool> l_GatewayEverReplied{false};

#if ENABLE_WIFI
    static DRAM_ATTR WiFiUDP l_Udp;

    // Writer function and flag combo
    struct NetworkReader::ReaderEntry
    {
        std::function<void()> reader;
        std::atomic_ulong     readInterval;
        std::atomic_ulong     lastReadMs;
        std::atomic_bool      flag = false;
        std::atomic_bool      canceled = false;
        bool                  runWhilePaused = false;   // e.g. the NTP clock sync, which isn't an effect's fetch

        ReaderEntry(std::function<void()> r, unsigned long interval)
            : reader(std::move(r)), lastReadMs(0), readInterval(interval) {}

        ReaderEntry(std::function<void()> r, unsigned long interval, unsigned long lastRead, bool f, bool c)
            : reader(std::move(r)), readInterval(interval), lastReadMs(lastRead), flag(f), canceled(c) {}
    };
#endif

    // Identity Implementations - eFuse sourced hardware identity

    // GetMacAddress
    //
    // Reads the hardware identity directly from the eFuses. This is stable
    // even without a WiFi radio chip and is available immediately at boot.
    String GetMacAddress(const char* separator)
    {
        uint8_t mac[6];
        esp_efuse_mac_get_default(mac);
        return str_sprintf("%02x%s%02x%s%02x%s%02x%s%02x%s%02x",
            mac[0], separator, mac[1], separator, mac[2], separator,
            mac[3], separator, mac[4], separator, mac[5]);
    }

    const char *WLtoString(int status)
    {
        switch (status)
        {
            case 255: return "WL_NO_SHIELD";
            case 0:   return "WL_IDLE_STATUS";
            case 1:   return "WL_NO_SSID_AVAIL";
            case 2:   return "WL_SCAN_COMPLETED";
            case 3:   return "WL_CONNECTED";
            case 4:   return "WL_CONNECT_FAILED";
            case 5:   return "WL_CONNECTION_LOST";
            case 6:   return "WL_DISCONNECTED";
            default:  return "WL_UNKNOWN_STATUS";
        }
    }

    // SetSocketBlockingEnabled
    //
    // In blocking mode, socket API calls wait until the operation is complete before returning control to the application.
    // In non-blocking mode, socket API calls return immediately. If an operation cannot be completed immediately, the function
    // returns an error (usually EWOULDBLOCK or EAGAIN).
    bool SetSocketBlockingEnabled(int fd, bool blocking)
    {
        if (fd < 0) return false;
        int flags = fcntl(fd, F_GETFL, 0);
        if (flags < 0) return false;
        if (blocking) flags &= ~O_NONBLOCK;
        else          flags |= O_NONBLOCK;
        return fcntl(fd, F_SETFL, flags) == 0;
    }

#if ENABLE_WIFI

    // WiFi-Specific Implementations

    static bool HasUsableStaIp()
    {
        const bool hasIp = WiFi.localIP() != IPAddress(0, 0, 0, 0);
        return hasIp && (l_HasStaIp.load() || WiFi.status() == WL_CONNECTED);
    }

    bool IsWiFiConnected() { return WiFi.isConnected() && HasUsableStaIp(); }
    int  GetWiFiStatus()    { return (int)WiFi.status(); }
    int  GetWiFiRSSI()      { return WiFi.RSSI(); }

    static void DisableWiFiPowerSave(const char *reason)
    {
        WiFi.setSleep(false);
        esp_err_t err = esp_wifi_set_ps(WIFI_PS_NONE);
        if (err == ESP_OK)
            debugI("WiFi power save disabled (%s)", reason);
        else
            debugW("esp_wifi_set_ps(WIFI_PS_NONE) failed (%s): %d", reason, (int)err);
    }

    // Apply the standard NightDriver WiFi station-mode configuration.
    void SetWiFiModeSTA()
    {
        WiFi.persistent(false);
        WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
        WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
        WiFi.mode(WIFI_STA);
        DisableWiFiPowerSave("STA mode");
    }

    String GetWiFiLocalIP() { return HasUsableStaIp() ? WiFi.localIP().toString() : String("0.0.0.0"); }

    bool GetWiFiHostByName(const char *hostname, IPAddress &ip)
    {
        return WiFi.hostByName(hostname, ip) == 1;
    }

    #define WIFI_WAIT_BASE      4000    // Initial time to wait for WiFi to come up, in ms
    #define WIFI_WAIT_INCREASE  1000    // Increase of WiFi waiting time per cycle, in ms
    #define WIFI_WAIT_MAX       60000   // Maximum gap between retries, in ms

    #define WIFI_WAIT_INIT      (WIFI_WAIT_BASE - WIFI_WAIT_INCREASE)

    static void EnsureNetworkServicesStarted()
    {
        if (!g_ptrSystem)
            return;

        #if ENABLE_WEBSERVER
            if (g_ptrSystem->HasWebServer() && !g_ptrSystem->GetWebServer().IsRunning())
                g_ptrSystem->GetWebServer().Start();
        #endif

        #if WEB_SOCKETS_ANY_ENABLED
            if (g_ptrSystem->HasWebSocketServer() && !g_ptrSystem->GetWebSocketServer().IsRunning())
                g_ptrSystem->GetWebSocketServer().Start();
        #endif
    }

    // ConnectToWiFi
    //
    // Try to connect to WiFi using the SSID and password passed as arguments
    WiFiConnectResult ConnectToWiFi(const String &ssid, const String &password)
    {
        return ConnectToWiFi(&ssid, &password);
    }

    // ConnectToWiFi
    //
    // Try to connect to WiFi using either the SSID and password pointed to by arguments, or the credentials
    // that were saved from an earlier call if no/nullptr arguments are passed.
    WiFiConnectResult ConnectToWiFi(const String *ssid, const String *password)
    {
        static bool bInitialized = false;
        if (!bInitialized)
        {
            WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {
                if (event == ARDUINO_EVENT_WIFI_READY)
                    l_bWifiDriverReady = true;
                else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP)
                {
                    l_HasStaIp.store(true);
                    l_LastGatewayReplyMs.store(millis());   // Fresh stall window for the new connection
                    DisableWiFiPowerSave("GOT_IP");
                    const String &hostname = g_ptrSystem ? g_ptrSystem->GetDeviceConfig().GetHostname() : String();
                    debugI("WiFi GOT_IP: hostname=%s.local ip=%s gateway=%s subnet=%s dns=%s",
                           hostname.c_str(),
                           WiFi.localIP().toString().c_str(),
                           WiFi.gatewayIP().toString().c_str(),
                           WiFi.subnetMask().toString().c_str(),
                           WiFi.dnsIP().toString().c_str());
                    // Printed directly (not just through the debugI level/tag machinery) so
                    // it's unmissable on the serial console when telling multiple boards apart -
                    // this is the one line that answers "which physical device is this, and
                    // where is it on the network."
                    Serial.printf("Network: %s.local is at %s\n", hostname.c_str(), WiFi.localIP().toString().c_str());
                }
                else if (event == ARDUINO_EVENT_WIFI_STA_LOST_IP)
                {
                    l_HasStaIp.store(false);
                    debugW("WiFi LOST_IP");
                }
                else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
                {
                    l_HasStaIp.store(false);
                    l_LastWiFiDisconnectReason.store(info.wifi_sta_disconnected.reason);
                    l_WiFiDisconnects++;
                    debugW("WiFi Disconnected. Reason: %d", info.wifi_sta_disconnected.reason);
                }
            });
            SetWiFiModeSTA();

            bInitialized = true;
        }

        static bool bPreviousConnection = false;
        static bool bReportedDisconnected = false;
        static unsigned long millisAtLastAttempt = 0;
        static unsigned long retryDelay = WIFI_WAIT_INIT;
        static String WiFi_ssid;
        static String WiFi_password;

        bool explicitCredentials = (ssid != nullptr && password != nullptr);

        // If credentials are explicitly supplied, always start a fresh connection attempt.
        // This matters for USB provisioning, where the same SSID may be submitted with a
        // corrected or intentionally repeated password.
        if (explicitCredentials)
        {
            WiFi_ssid = *ssid;
            WiFi_password = *password;
            retryDelay = WIFI_WAIT_INIT;
            debugI("WiFi credentials passed for SSID \"%s\"", WiFi_ssid.c_str());
        }
        else if (bPreviousConnection && IsWiFiConnected())
        {
            // Start the backoff over for the next outage. Without this it only
            // ever grew, so after a few weeks of reconnects it sat at
            // WIFI_WAIT_MAX and any attempt that didn't stick first time cost a
            // full minute dark (Deck2's 52-57 s outages).
            retryDelay = WIFI_WAIT_INIT;
            return WiFiConnectResult::Connected;
        }

        // (Re)connect if credentials were explicitly provided, or our last attempt was long enough ago
        if (explicitCredentials || millisAtLastAttempt == 0 || millis() - millisAtLastAttempt >= retryDelay)
        {
            millisAtLastAttempt = millis();
            retryDelay = std::min<unsigned long>(retryDelay + WIFI_WAIT_INCREASE, WIFI_WAIT_MAX);

            if (WiFi_ssid.length() == 0)
            {
                debugW("WiFi credentials not set, cannot connect.");
                return WiFiConnectResult::NoCredentials;
            }

            const String &hostname = g_ptrSystem->GetDeviceConfig().GetHostname();
            if (hostname.length() > 0)
                WiFi.setHostname(hostname.c_str());

            if (explicitCredentials || WiFi.status() == WL_CONNECT_FAILED)
            {
                // Explicit credentials mean Improv or startup asked for a new
                // connection attempt. Clear the driver's STA AP config so
                // WiFi.begin cannot short-circuit as "already connected" when
                // the SSID is unchanged.
                WiFi.disconnect(false, explicitCredentials);
                l_HasStaIp.store(false);
                bPreviousConnection = false;
                bReportedDisconnected = false;

                const unsigned long disconnectStarted = millis();
                while (IsWiFiConnected() && millis() - disconnectStarted < 2000)
                    delay(20);

                if (IsWiFiConnected())
                    debugW("WiFi remained connected after disconnect request; starting the new attempt anyway.");
            }

            debugW("Connecting to Wifi SSID: \"%s\" - ESP32 Free Memory: %zu, PSRAM:%zu, PSRAM Free: %zu\n",
                   WiFi_ssid.c_str(), (size_t)ESP.getFreeHeap(), (size_t)ESP.getPsramSize(), (size_t)ESP.getFreePsram());

#if SOC_WIFI_SUPPORT_5G
            // Dual-band chips (ESP32-C5): with one SSID on both bands, the strongest AP wins and
            // 2.4 GHz usually reads several dB hotter, yet 5 GHz is far less congested. Arduino's
            // begin() zeroes the whole STA config, so configure without connecting, give 5 GHz
            // APs an RSSI head start, then connect.
            #ifndef WIFI_5G_PREFERENCE_DB
                #define WIFI_5G_PREFERENCE_DB 15
            #endif
            WiFi.begin(WiFi_ssid.c_str(), WiFi_password.c_str(), 0, nullptr, false);
            if (wifi_config_t conf; esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK)
            {
                conf.sta.threshold.rssi_5g_adjustment = WIFI_5G_PREFERENCE_DB;
                esp_wifi_set_config(WIFI_IF_STA, &conf);
            }
            if (const auto error = esp_wifi_connect(); error != ESP_OK)
                debugW("esp_wifi_connect failed: %s", esp_err_to_name(error));
#else
            WiFi.begin(WiFi_ssid.c_str(), WiFi_password.c_str());
#endif

            debugV("Done Wifi.begin, waiting for connection...");
        }

        if (IsWiFiConnected())
        {
            retryDelay = WIFI_WAIT_INIT;
            DisableWiFiPowerSave("connected");
            debugW("Connected to AP with BSSID: \"%s\" on channel %d, RSSI %d, received IP: %s", WiFi.BSSIDstr().c_str(), (int)WiFi.channel(), (int)WiFi.RSSI(), WiFi.localIP().toString().c_str());
            debugI("WiFi network: subnet=%s gateway=%s dns=%s rssi=%d",
                   WiFi.subnetMask().toString().c_str(),
                   WiFi.gatewayIP().toString().c_str(),
                   WiFi.dnsIP().toString().c_str(),
                   WiFi.RSSI());
        }
        else
        // Additional services onwards are reliant on network so return if WiFi is not up (yet)
        {
            if (!bReportedDisconnected)
            {
                debugW("Not yet connected to WiFi, waiting...");
                bReportedDisconnected = true;
            }
            return WiFiConnectResult::Disconnected;
        }

        // If we were connected before, network-dependent services will have been started already
        if (bPreviousConnection)
            return WiFiConnectResult::Connected;

        bPreviousConnection = true;
        bReportedDisconnected = false;

        #if ENABLE_OTA
            SetupOTA(String(WiFi.getHostname()));
        #endif
        #if ENABLE_NTP
            static bool bUdpInitialized = false;
            if (!bUdpInitialized)
            {
                l_Udp.begin(1234);     // Use a fixed local port for NTP responses
                bUdpInitialized = true;
            }
            NTPTimeClient::UpdateClockFromWeb(&l_Udp);
        #endif

        EnsureNetworkServicesStarted();

        return WiFiConnectResult::Connected;
    }

    #if ENABLE_NTP
        void UpdateNTPTime()
        {
            static unsigned long lastUpdate = 0;
            if (IsWiFiConnected())
            {
                // Once the time is set, resync every NTP_DELAY_SECONDS against the configured
                // server, or every NTP_LOCAL_DELAY_SECONDS while LED-Central is sending frames
                // (NTPTimeClient then uses its host, so frequent syncs cost nothing and keep
                // every controller's frames lined up despite crystal drift).
                uint32_t frameSender;
                const unsigned long interval = GetRecentFrameSender(frameSender, NTP_DELAY_SECONDS * 1000UL)
                                             ? NTP_LOCAL_DELAY_SECONDS : NTP_DELAY_SECONDS;
                if (!NTPTimeClient::HasClockBeenSet() || (millis() - lastUpdate) > interval * 1000)
                {
                    if (NTPTimeClient::UpdateClockFromWeb(&l_Udp))
                        lastUpdate = millis();
                }
            }
        }
    #endif

    // Non-volatile Storage for WiFi Credentials

    // GetWiFiConfigKey
    //
    // Creates a unique key for storing/retrieving WiFi credentials in NVS.
    // The key is a combination of a base key (like "WiFi_ssid") and the
    // credential source, ensuring different credential sets don't overwrite
    // each other.
    static inline String GetWiFiConfigKey(WifiCredSource source, const String &key)
    {
        return String(key + "_" + (int)source);
    }

    // ReadWiFiConfig
    //
    // Attempts to read the WiFi ssid and password from NVS storage strings.  The keys
    // for those name-value pairs are made from the variable names (WiFi_ssid, WiFi_Password)
    // directly.  Limited to 63 characters in both cases, which is the WPA2 ssid limit.
    bool ReadWiFiConfig(WifiCredSource source, String &WiFi_ssid, String &WiFi_password)
    {
        char szBuffer[64];
        nvs_handle_t nvsROHandle;
        if (nvs_open("storage", NVS_READONLY, &nvsROHandle) != ESP_OK) return false;

        size_t len = std::size(szBuffer);
        if (nvs_get_str(nvsROHandle, GetWiFiConfigKey(source, "WiFi_ssid").c_str(), szBuffer, &len) != ESP_OK)
        {
            nvs_close(nvsROHandle);
            return false;
        }
        WiFi_ssid = szBuffer;

        len = std::size(szBuffer);
        if (nvs_get_str(nvsROHandle, GetWiFiConfigKey(source, "WiFi_password").c_str(), szBuffer, &len) != ESP_OK)
        {
            nvs_close(nvsROHandle);
            return false;
        }
        WiFi_password = szBuffer;
        nvs_close(nvsROHandle);
        return true;
    }

    // WriteWiFiConfig
    //
    // Attempts to write the WiFi ssid and password to NVS storage strings.  The keys
    // for those name-value pairs are made from the variable names (WiFi_ssid, WiFi_Password)
    // directly.  It's not transactional, so it could conceivably succeed at writing
    // the ssid and not the password (but will still report failure).  Does not
    // enforce length limits on values given, so conceivable you could write longer
    // pairs than you could read, but they wouldn't work on WiFi anyway.
    bool WriteWiFiConfig(WifiCredSource source, const String &WiFi_ssid, const String &WiFi_password)
    {
        nvs_handle_t nvsRWHandle;
        if (nvs_open("storage", NVS_READWRITE, &nvsRWHandle) != ESP_OK) return false;

        bool success = (nvs_set_str(nvsRWHandle, GetWiFiConfigKey(source, "WiFi_ssid").c_str(), WiFi_ssid.c_str()) == ESP_OK) &&
                       (nvs_set_str(nvsRWHandle, GetWiFiConfigKey(source, "WiFi_password").c_str(), WiFi_password.c_str()) == ESP_OK);

        if (success) nvs_commit(nvsRWHandle);
        nvs_close(nvsRWHandle);
        return success;
    }

    bool IsProvisioningActive() { return l_ProvisioningActive.load(); }
    void SetProvisioningActive(bool active) { l_ProvisioningActive.store(active); }
    int  GetLastWiFiDisconnectReason() { return l_LastWiFiDisconnectReason.load(); }
    void ClearLastWiFiDisconnectReason() { l_LastWiFiDisconnectReason.store(0); }

    // CheckWiFiLossWatchdog
    //
    // ConnectToWiFi's retry loop should bring a dropped connection back within
    // a minute, but deployed boards have been seen to drop off the network and
    // never return - still running local effects, unreachable until power
    // cycled. Rebooting is the one recovery that doesn't depend on the WiFi
    // driver or the network thread being in a sane state. 0 disables it.

    #ifndef WIFI_LOST_REBOOT_MS
        #define WIFI_LOST_REBOOT_MS (3 * 60 * 1000)
    #endif

    // __NOINIT_ATTR memory keeps its contents across a software restart but
    // is garbage after power-on, hence the magic value.
    static constexpr uint32_t kWiFiWatchdogMagic = 0x57494649; // "WIFI"
    static __NOINIT_ATTR uint32_t l_WiFiWatchdogMagic;
    static __NOINIT_ATTR uint32_t l_WiFiWatchdogReboots;
    static __NOINIT_ATTR int32_t  l_WiFiWatchdogLastReason;

    static void EnsureWiFiWatchdogStateValid()
    {
        if (l_WiFiWatchdogMagic != kWiFiWatchdogMagic || esp_reset_reason() == ESP_RST_POWERON)
        {
            l_WiFiWatchdogMagic      = kWiFiWatchdogMagic;
            l_WiFiWatchdogReboots    = 0;
            l_WiFiWatchdogLastReason = 0;
        }
    }

    uint32_t GetWiFiWatchdogReboots()    { EnsureWiFiWatchdogStateValid(); return l_WiFiWatchdogReboots; }
    int      GetWiFiWatchdogLastReason() { EnsureWiFiWatchdogStateValid(); return l_WiFiWatchdogLastReason; }
    uint32_t GetWiFiDisconnects()        { return l_WiFiDisconnects.load(); }
    uint32_t GetWiFiStallReconnects()    { return l_WiFiStallReconnects.load(); }

    // Milliseconds since the gateway last answered (or since GOT_IP restarted the window).
    //
    // The ping task can store a fresh reply time at any moment. Written as
    // `millis() - l_LastGatewayReplyMs.load()`, the compiler may read the clock
    // first; a reply landing in between leaves the stored time ahead of `now`,
    // and the unsigned subtraction wraps to ~49 days - which the stall watchdog
    // took as a 60 s silence and tore down a healthy link (2026-11: ~280 forced
    // reconnects in a week across the decks, every one with the gateway answering).
    // Loading the stored time first and clamping a negative age to 0 closes it.
    static uint32_t GatewayReplyAgeMs()
    {
        const uint32_t last = l_LastGatewayReplyMs.load();
        const int32_t  age  = (int32_t)(millis() - last);
        return age > 0 ? (uint32_t)age : 0;
    }

    int32_t GetGatewayReplyAgeMs()
    {
        if (!l_GatewayEverReplied.load()) return -1;
        return (int32_t)GatewayReplyAgeMs();
    }

    // CheckWiFiStall
    //
    // The loss watchdog below only sees a connection the driver reports as
    // down. Deck3 (2026-10-10/11) twice went 20-26 min passing no traffic at
    // all - not even unicast ping or ARP - while WiFi.isConnected() stayed
    // true the whole time, so nothing fired and it sat dark until it recovered
    // on its own. This pings the gateway every few seconds; when it stops
    // answering for WIFI_STALL_RECONNECT_MS the association is torn down and
    // rebuilt (a fresh handshake and group key), and a stall that survives
    // WIFI_STALL_REBOOT_MS of that reboots the board.
    //
    // Only armed once the gateway has replied at least once, so a router that
    // drops ICMP can't trigger reconnects. 0 disables it.

    #ifndef WIFI_STALL_RECONNECT_MS
        #define WIFI_STALL_RECONNECT_MS (60 * 1000)
    #endif
    #ifndef WIFI_STALL_REBOOT_MS
        #define WIFI_STALL_REBOOT_MS (5 * 60 * 1000)
    #endif

    // Recorded as WIFI_WATCHDOG_LAST_REASON when a stall forces a reboot;
    // outside the range of the driver's wifi_err_reason_t codes.
    static constexpr int kWiFiStallRebootReason = 1000;

    static void OnGatewayPingSuccess(esp_ping_handle_t, void *)
    {
        l_LastGatewayReplyMs.store(millis());
        l_GatewayEverReplied.store(true);
    }

    static void CheckWiFiStall()
    {
        if (WIFI_STALL_RECONNECT_MS == 0)
            return;

        static esp_ping_handle_t s_ping = nullptr;
        static uint32_t s_pingTarget = 0;
        static unsigned long s_stallStartMs = 0;

        // (Re)start the ping session whenever the gateway changes - including
        // the first time we have one.
        const IPAddress gateway = WiFi.gatewayIP();
        const uint32_t target = (uint32_t)gateway;
        if (target == 0)
            return;

        if (s_ping == nullptr || target != s_pingTarget)
        {
            if (s_ping != nullptr)
            {
                esp_ping_stop(s_ping);
                esp_ping_delete_session(s_ping);
                s_ping = nullptr;
            }

            esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
            IP_ADDR4(&config.target_addr, gateway[0], gateway[1], gateway[2], gateway[3]);
            config.count       = ESP_PING_COUNT_INFINITE;
            config.interval_ms = 5000;
            config.timeout_ms  = 1000;

            esp_ping_callbacks_t callbacks = {};
            callbacks.on_ping_success = OnGatewayPingSuccess;

            if (esp_ping_new_session(&config, &callbacks, &s_ping) != ESP_OK)
            {
                debugW("Could not start the gateway ping for the WiFi stall watchdog");
                s_ping = nullptr;
                return;
            }
            s_pingTarget = target;
            l_LastGatewayReplyMs.store(millis());
            esp_ping_start(s_ping);
        }

        if (!l_GatewayEverReplied.load() || l_ProvisioningActive.load())
            return;

        if (GatewayReplyAgeMs() < WIFI_STALL_RECONNECT_MS)
        {
            s_stallStartMs = 0;
            return;
        }

        if (s_stallStartMs == 0)
            s_stallStartMs = millis();

        if (millis() - s_stallStartMs >= WIFI_STALL_REBOOT_MS)
        {
            EnsureWiFiWatchdogStateValid();
            l_WiFiWatchdogReboots++;
            l_WiFiWatchdogLastReason = kWiFiStallRebootReason;
            debugE("WiFi connected but gateway silent for %lu s despite reconnects, rebooting",
                   (unsigned long)(WIFI_STALL_REBOOT_MS / 1000));
            Serial.flush();
            delay(100);
            ESP.restart();
        }

        l_WiFiStallReconnects++;
        debugW("WiFi connected but gateway %s silent for %lu s, reconnecting",
               gateway.toString().c_str(), (unsigned long)(WIFI_STALL_RECONNECT_MS / 1000));
        // Dropping the association is enough: the network thread's
        // ConnectToWiFi loop - the one place that calls WiFi.begin - sees the
        // disconnect and reconnects, and GOT_IP restarts the stall window.
        WiFi.disconnect();
    }

    void CheckWiFiLossWatchdog()
    {
        static bool s_everConnected = false;
        static unsigned long s_lastConnectedMs = 0;

        if (IsWiFiConnected())
        {
            s_everConnected = true;
            s_lastConnectedMs = millis();
            CheckWiFiStall();
            return;
        }

        if (WIFI_LOST_REBOOT_MS == 0)
            return;

        // Never connected means bad credentials or no AP in range, which a
        // reboot won't fix; Improv owns WiFi while it's provisioning.
        if (!s_everConnected || l_ProvisioningActive.load())
            return;

        if (millis() - s_lastConnectedMs < WIFI_LOST_REBOOT_MS)
            return;

        EnsureWiFiWatchdogStateValid();
        l_WiFiWatchdogReboots++;
        l_WiFiWatchdogLastReason = l_LastWiFiDisconnectReason.load();
        debugE("WiFi lost for %lu s (last disconnect reason %d), rebooting",
               (unsigned long)(WIFI_LOST_REBOOT_MS / 1000), (int)l_WiFiWatchdogLastReason);
        Serial.flush();
        delay(100);
        ESP.restart();
    }

    // ClearWiFiConfig
    //
    // Attempts to erase the WiFi ssid and password for a given source from NVS
    // storage. The keys for the name-value pairs are constructed based on the
    // source. This operation is not transactional; it's possible for one key
    // to be erased successfully while the other fails.
    bool ClearWiFiConfig(WifiCredSource source)
    {
        nvs_handle_t nvsRWHandle;
        if (nvs_open("storage", NVS_READWRITE, &nvsRWHandle) != ESP_OK) return false;

        // Don't allow shortcut operation here. erase BOTH keys, even
        // if first one errors.
        bool success = true;
        esp_err_t err = nvs_erase_key(nvsRWHandle, GetWiFiConfigKey(source, "WiFi_ssid").c_str());
        if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
            success = false;
        }

        err = nvs_erase_key(nvsRWHandle, GetWiFiConfigKey(source, "WiFi_password").c_str());
        if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
            success = false;
        }

        if (success) nvs_commit(nvsRWHandle);
        nvs_close(nvsRWHandle);
        return success;
    }

    // NetworkReader Implementation

    size_t NetworkReader::RegisterReader(const std::function<void()> &reader, unsigned long interval, bool flag, bool runWhilePaused)
    {
        auto entry = make_shared_internal<ReaderEntry>(reader, interval);
        entry->runWhilePaused = runWhilePaused;
        readers.push_back(entry);
        if (interval) entry->lastReadMs.store(millis());
        if (flag) FlagReader(readers.size() - 1);
        return readers.size() - 1;
    }

    void NetworkReader::FlagReader(size_t index)
    {
        if (index < readers.size())
        {
            readers[index]->flag.store(true);
            WakeTask();
        }
    }

    void NetworkReader::CancelReader(size_t index)
    {
        if (index < readers.size())
        {
            auto &entry = *readers[index];
            entry.canceled.store(true);
            entry.readInterval.store(0);
            entry.flag.store(false);
        }
    }

    // NetworkReader ITaskService hooks
    //
    // Start/Stop/IsRunning are inherited final from ITaskService; this class
    // only supplies the task config and the network handling loop body. The
    // task drives WiFi reconnect, OTA pumping, mDNS, and the registered-reader
    // dispatch (effects pulling data from RESTful APIs etc.).

    ITaskService::TaskConfig NetworkReader::GetTaskConfig() const
    {
        return TaskConfig {
            "NetworkHandlingLoop",
            NET_STACK_SIZE,
            NET_PRIORITY,
            NET_CORE,
            2000   // Stop timeout: notifyWait can be up to ~1s.
        };
    }

    // NetworkReader::Run
    //
    // Pumps the various network loops and sets the time periodically, as well
    // as reconnecting to WiFi if the connection drops. Also pumps the OTA
    // (Over the air updates) loop. Used to be the free function
    // NetworkHandlingLoopEntry; absorbed here so the friend pattern goes away
    // and the lifecycle is consistent with the other services.

    void NetworkReader::Run()
    {
        constexpr unsigned long kReaderDispatchGapMs = 1000;

        unsigned long lastConnected = millis();
        unsigned long lastWebSocketCleanup = 0;
        if (!MDNS.begin("esp32")) Serial.println("Error starting mDNS");

        TickType_t notifyWait = 0;
        while (!ShouldShutdown())
        {
            ulTaskNotifyTake(pdTRUE, notifyWait);

            if (ShouldShutdown())
                break;

            EVERY_N_SECONDS(1)
            {
                // While Improv is actively provisioning, it owns the WiFi
                // state machine. Skipping our reconnect retry here prevents
                // both code paths from concurrently calling WiFi.disconnect /
                // WiFi.begin and confusing the ESP-IDF driver.
                if (!l_ProvisioningActive.load())
                {
                    auto res = ConnectToWiFi();
                    if (res == WiFiConnectResult::Connected)
                    {
                        lastConnected = millis();
                        #if WEB_SOCKETS_ANY_ENABLED
                            // AsyncWebSocket client cleanup is useful, but doing it every second while
                            // frame preview traffic is active can churn otherwise healthy clients. Keep
                            // it periodic and infrequent so it only reaps genuinely stale connections.
                            if (millis() - lastWebSocketCleanup >= 15000)
                            {
                                lastWebSocketCleanup = millis();
                                if (g_ptrSystem && g_ptrSystem->HasWebSocketServer())
                                    g_ptrSystem->GetWebSocketServer().CleanupClients();
                            }
                        #endif
                    }
                    else
                    {
                        #if WAIT_FOR_WIFI
                            if (res != WiFiConnectResult::NoCredentials && (millis() - lastConnected) > WIFI_WAIT_MAX)
                            {
                                debugE("Rebooting due to no Wifi.");
                                delay(5000);
                                ESP.restart();
                            }
                        #endif
                    }
                }
            }

            if (!IsWiFiConnected())
            {
                notifyWait = pdMS_TO_TICKS(1000);
                continue;
            }

            EnsureNetworkServicesStarted();

            unsigned long now = millis();
            unsigned long nextEventMs = kReaderDispatchGapMs;

            // While paused, every entry's interval clock is left frozen (lastReadMs
            // untouched) rather than skipped-but-still-ticking, so a reader that's
            // been paused for hours doesn't fire a burst of catch-up requests the
            // instant it's unpaused - it just resumes as if no time had passed.
            const bool paused = _readersPaused.load();
            {
                for (auto &entryPtr : readers)
                {
                    auto &entry = *entryPtr;
                    if (entry.canceled.load()) continue;
                    if (paused && !entry.runWhilePaused) continue;

                    unsigned long interval = entry.readInterval.load();
                    if (interval)
                    {
                        unsigned long target = entry.lastReadMs.load() + interval;
                        if (target <= now || (now < entry.lastReadMs.load()))
                            entry.flag.store(true);

                        unsigned long remaining = (target > now) ? (target - now) : 0;
                        if (remaining < nextEventMs) nextEventMs = remaining;
                    }

                    if (entry.flag.exchange(false))
                    {
                        if (entry.reader)
                            entry.reader();
                        entry.lastReadMs.store(millis());
                    }
                }
            }
            notifyWait = pdMS_TO_TICKS(nextEventMs);
        }

        // Tear down mDNS so a subsequent Stop()/Start() cycle doesn't double-
        // register the "esp32" hostname (the underlying mdns component will
        // refuse to re-init while it still holds an active responder).
        // I'm not convinced MDNS even works, but this is the polite thing to do if it does.

        MDNS.end();
    }

    void DoStatsCommand(const DebugCLI::cli_argv &)
    {
        const auto& config = g_ptrSystem->GetDeviceConfig();

        DebugCLI::cli_printf("%s:%zux%zu %zuK %ddB:%s",
            FLASH_VERSION_NAME, g_ptrSystem->GetDevices().size(),
            config.GetActiveLEDCount(), (size_t)(ESP.getFreeHeap()/1024), abs(WiFi.RSSI()),
            IsWiFiConnected() ? WiFi.localIP().toString().c_str() : "None");
        if (g_ptrSystem->HasBufferManagers())
        {
            auto &bufferManager = g_ptrSystem->GetBufferManagers()[0];
            // Buffer indices are mutated by the socket task and consumed by
            // the render task; status reads need the same mutex or they can
            // sample a half-updated ring state on the other core.
            std::lock_guard guard(g_buffer_mutex);
            DebugCLI::cli_printf("BUFR:%02zu/%02zu [%lufps]",
                (size_t)bufferManager.Depth(), (size_t)bufferManager.BufferCount(),
                (unsigned long)g_Values.FPS);
            DebugCLI::cli_printf("DATA:%+04.2f-%+04.2f",
                (float)bufferManager.AgeOfOldestBuffer(), (float)bufferManager.AgeOfNewestBuffer());
        }

        #if ENABLE_AUDIO
        DebugCLI::cli_printf("g_Analyzer._VU: %.2f, g_Analyzer._MinVU: %.2f, g_Analyzer._PeakVU: %.2f, g_Analyzer.gVURatio: %.2f",
            g_Analyzer.VU(), g_Analyzer.MinVU(), g_Analyzer.PeakVU(), g_Analyzer.VURatio());
        #endif

        #if INCOMING_WIFI_ENABLED
        auto& socketServer = g_ptrSystem->GetSocketServer();
        DebugCLI::cli_printf("Socket clients: %zu/%zu, partial packet bytes: %zu",
            socketServer.CountActiveClients(), SocketServer::MaxClients(), socketServer.PendingPacketBytes());
        #endif
    }

    void InitNetworkCLI()
    {
        static const DebugCLI::command cmds[] = {
            #if ENABLE_NTP
            { "clock", "Refresh time from server", "Refreshing Time from Server",
                [](const DebugCLI::cli_argv &) { NTPTimeClient::UpdateClockFromWeb(&l_Udp); }
            },
            #endif
            { "stats", "Display system statistics", "Displaying statistics",
                DoStatsCommand
            }
        };
        DebugCLI::RegisterCommands(cmds, std::size(cmds));
    }

#else

    // Stub WiFi Implementations (Enabled-independent API)

    bool IsWiFiConnected() { return false; }
    int  GetWiFiStatus()    { return 0; }
    int  GetWiFiRSSI()      { return 0; }
    void SetWiFiModeSTA()   {}

    String GetWiFiLocalIP() { return "0.0.0.0"; }

    bool GetWiFiHostByName(const char *, IPAddress &) { return false; }

    WiFiConnectResult ConnectToWiFi(const String &, const String &) { return WiFiConnectResult::NoCredentials; }
    WiFiConnectResult ConnectToWiFi(const String *, const String *) { return WiFiConnectResult::NoCredentials; }

    void UpdateNTPTime() {}
    bool ReadWiFiConfig(WifiCredSource, String &, String &) { return false; }
    bool WriteWiFiConfig(WifiCredSource, const String &, const String &) { return false; }
    bool ClearWiFiConfig(WifiCredSource) { return false; }

    bool IsProvisioningActive()            { return false; }
    void SetProvisioningActive(bool)       {}
    int  GetLastWiFiDisconnectReason()     { return 0; }
    void ClearLastWiFiDisconnectReason()   {}
    void     CheckWiFiLossWatchdog()       {}
    uint32_t GetWiFiWatchdogReboots()      { return 0; }
    int      GetWiFiWatchdogLastReason()   { return 0; }
    uint32_t GetWiFiDisconnects()          { return 0; }
    uint32_t GetWiFiStallReconnects()      { return 0; }
    int32_t  GetGatewayReplyAgeMs()        { return -1; }

    // The network handling loop is gone in non-WiFi builds; NetworkReader
    // is only declared when ENABLE_WIFI=1 (see nd_network.h).

    void InitNetworkCLI() {}

#endif // ENABLE_WIFI

} // namespace nd_network

// Global Support Helpers

#if ENABLE_ESPNOW
void onReceiveESPNOW(const uint8_t *macAddr, const uint8_t *data, int dataLen)
{
    struct Message { uint8_t cbSize; uint8_t command; uint32_t arg1; } __attribute__((packed));
    Message message;
    if (dataLen < sizeof(message)) return;
    memcpy(&message, data, sizeof(message));
    switch (message.command)
    {
        case 1: g_ptrSystem->GetEffectManager().NextEffect(); break;
        case 2: g_ptrSystem->GetEffectManager().PreviousEffect(); break;
        case 3: g_ptrSystem->GetEffectManager().SetCurrentEffectIndex(message.arg1); break;
    }
}
#endif

// RemoteLoopEntry was migrated into RemoteControl::Run() (ITaskService).

String urlEncode(const String &str)
{
    String encoded = "";
    for (int i = 0; i < str.length(); i++)
    {
        char c = str.charAt(i);
        if (isalnum(c)) encoded += c;
        else {
            encoded += '%';
            encoded += str_sprintf("%02X", (uint8_t)c);
        }
    }
    return encoded;
}

// SetupOTA
//
// Set up the over-the-air programming info so that we can be flashed over WiFi
void SetupOTA(const String &strHostname)
{
#if ENABLE_OTA
    ArduinoOTA.setRebootOnSuccess(true);
    if (!strHostname.isEmpty())
        ArduinoOTA.setHostname(strHostname.c_str());
    else
        ArduinoOTA.setMdnsEnabled(false);

    ArduinoOTA.onStart([]() {
        g_Values.UpdateStarted = true;

        debugI("Start updating from OTA %s",
            ArduinoOTA.getCommand() == U_FLASH ? "sketch" : "filesystem");

        #if ENABLE_REMOTE
            g_ptrSystem->GetRemoteControl().end();
        #endif
    }).onEnd([]() {
        debugI("\nEnd OTA");
        g_Values.UpdateStarted = false;
    }).onProgress([](unsigned int progress, unsigned int total) {
        static uint last_time = millis();
        if (millis() - last_time > 1000)
        {
            last_time = millis();
            auto p = (progress / (total / 100));
            debugI("OTA Progress: %u%%\r", p);

            #if USE_HUB75
                std::scoped_lock guard(g_render_mutex, g_effect_manager_mutex);
                auto pMatrix = std::static_pointer_cast<HUB75GFX>(g_ptrSystem->GetEffectManager().GetBaseGraphics()[0]);
                pMatrix->SetCaption(str_sprintf("Update:%d%%", p), CAPTION_TIME);
            #endif
        }
        else
        {
            debugV("OTA Progress: %u%%\r", (progress / (total / 100)));
        }
    }).onError([](ota_error_t error) {
        g_Values.UpdateStarted = false;
        debugE("OTA Error [%u]: ", error);

        if (error == OTA_AUTH_ERROR) debugW("Auth Failed");
        else if (error == OTA_BEGIN_ERROR) debugW("Begin Failed");
        else if (error == OTA_CONNECT_ERROR) debugW("Connect Failed");
        else if (error == OTA_RECEIVE_ERROR) debugW("Receive Failed");
        else if (error == OTA_END_ERROR) debugW("End Failed");
        throw std::runtime_error("OTA Flash update failed.");
    });
    ArduinoOTA.begin();
#endif
}

void ConfirmUpdate()
{
#if ENABLE_OTA
    esp_ota_mark_app_valid_cancel_rollback();
#endif
}

#if ENABLE_WIFI
// ProcessIncomingData
//
// Code that actually handles whatever comes in on the socket.  Must be known good data
// as this code does not validate!  This is where the commands and pixel data are received
// from the server.
bool ProcessIncomingData(allocated_unique_ptr<uint8_t[]> &payloadData, size_t payloadLength)
{
    #if !INCOMING_WIFI_ENABLED
        return false;
    #else
        if (!payloadData || payloadLength < STANDARD_DATA_HEADER_SIZE)
        {
            debugW("Incoming packet too short: %zu", payloadLength);
            return false;
        }

        uint16_t command16 = payloadData[1] << 8 | payloadData[0];

        debugV("payloadLength: %zu, command16: %d", payloadLength, command16);

        switch (command16)
        {
            // WIFI_COMMAND_PEAKDATA has a header plus NUM_BANDS floats that
            // will be used to set the audio peaks
            case WIFI_COMMAND_PEAKDATA:
            {
                #if ENABLE_AUDIO
                    uint16_t numbands  = WORDFromMemory(&payloadData[2]);
                    uint32_t length32  = DWORDFromMemory(&payloadData[4]);
                    uint64_t seconds   = ULONGFromMemory(&payloadData[8]);
                    uint64_t micros    = ULONGFromMemory(&payloadData[16]);

                    debugV("ProcessIncomingData -- Bands: %u, Length: %lu, Seconds: %llu, Micros: %llu ... ",
                           (unsigned int)numbands, (unsigned long)length32, seconds, micros);

                    size_t expectedLength = 0;
                    if (numbands != NUM_BANDS ||
                        length32 != numbands * sizeof(float) ||
                        !CheckedStandardPacketSize(length32, sizeof(uint8_t), expectedLength) ||
                        payloadLength < expectedLength)
                    {
                        debugW("Malformed peak data packet: bands=%u length=%lu payload=%zu",
                               (unsigned int)numbands, (unsigned long)length32, payloadLength);
                        return false;
                    }

                    // Data is transmitted as NUM_BANDS floats following the standard header
                    const uint8_t* dataStart = payloadData.get() + STANDARD_DATA_HEADER_SIZE;
                    const size_t availableFloats = (payloadLength > STANDARD_DATA_HEADER_SIZE)
                                                    ? (payloadLength - STANDARD_DATA_HEADER_SIZE) / sizeof(float)
                                                    : 0;
                    const size_t copyCount = std::min<size_t>(NUM_BANDS, std::min<size_t>(numbands, availableFloats));

                    PeakData peaks{}; // zero-initialized for any bands not provided
                    if (copyCount > 0)
                    {
                        auto pFloats = reinterpret_cast<const float *>(dataStart);
                        std::copy_n(pFloats, copyCount, peaks.begin());
                    }
                    g_Analyzer.SetPeakDataFromRemote(peaks);
                #endif
                return true;
            }

            // WIFI_COMMAND_PIXELDATA64 has a header plus length32 CRGBs
            case WIFI_COMMAND_PIXELDATA64:
            {
                uint16_t channel16 = WORDFromMemory(&payloadData[2]);
                uint32_t length32  = DWORDFromMemory(&payloadData[4]);
                uint64_t seconds   = ULONGFromMemory(&payloadData[8]);
                uint64_t micros    = ULONGFromMemory(&payloadData[16]);

                debugV("ProcessIncomingData -- Channel: %u, Length: %lu, Seconds: %llu, Micros: %llu ... ",
                       (unsigned int)channel16, (unsigned long)length32, seconds, micros);

                size_t expectedLength = 0;
                if (!CheckedStandardPacketSize(length32, sizeof(CRGB), expectedLength) || payloadLength < expectedLength)
                {
                    debugW("Malformed pixel data packet: length=%lu payload=%zu",
                           (unsigned long)length32, payloadLength);
                    return false;
                }

                // A Channel 0 request comes from a sender that predates the mask
                // and only knew about one channel, so it means channel 0 alone.
                // Another option here would be to draw on all channels (0xff)
                // instead of just one (0x01) if 0 is specified.
                channel16 = NormalizeChannelMask(channel16);

                // Go through the channel mask to see which bits are set in the channel16 specifier, and send the data to each and every
                // channel that matches the mask.  So if the send channel 7, that means the lowest 3 channels will be set.
                std::lock_guard guard(g_buffer_mutex);

                for (int iChannel = 0, channelMask = 1; iChannel < g_ptrSystem->GetBufferManagers().size(); iChannel++, channelMask <<= 1)
                {
                    if ((channelMask & channel16) != 0)
                    {
                        debugV("Processing for Channel %d", iChannel);

                        bool bDone = false;
                        auto &bufferManager = g_ptrSystem->GetBufferManagers()[iChannel];

                        // No pre-check against the channel's current (possibly shrunk) live LED
                        // count here: senders are always allowed to submit up to the compiled max
                        // regardless of what's presently configured, and LEDBuffer::UpdateFromWire()
                        // below validates against that fixed max on the buffer that actually receives
                        // the data. Rejecting - and thereby forcing the sender to reconnect - based on
                        // a transient, possibly-stale live count was both unnecessary and disruptive.

                        if (!bufferManager.IsEmpty())
                        {
                            auto pNewestBuffer = bufferManager.PeekNewestBuffer();
                            if (micros != 0 && pNewestBuffer->MicroSeconds() == micros && pNewestBuffer->Seconds() == seconds)
                            {
                                debugV("Updating existing buffer");
                                if (!pNewestBuffer->UpdateFromWire(payloadData.get(), payloadLength))
                                    return false;
                                bDone = true;
                            }
                        }
                        if (!bDone)
                        {
                            debugV("No match so adding new buffer");
                            auto pNewBuffer = bufferManager.GetNewBuffer();
                            if (!pNewBuffer || !pNewBuffer->UpdateFromWire(payloadData.get(), payloadLength))
                                return false;
                        }
                    }
                }
                return true;
            }

            default:
            {
                debugV("ProcessIncomingData -- Unknown command: 0x%x", command16);
                return false;
            }
        }
    #endif
}

// SocketServerTaskEntry was migrated into SocketServer::Run() (ITaskService).

#if COLORDATA_SERVER_ENABLED
// ColorStreamerService ITaskService hooks
//
// Start/Stop/IsRunning are inherited final from ITaskService; this class
// only supplies the task config and the per-frame color-streaming loop body.

ITaskService::TaskConfig ColorStreamerService::GetTaskConfig() const
{
    // DEFAULT_STACK_SIZE (2560 bytes) is tight for what this task actually
    // does: lwIP socket ops (accept/send), std::mutex via lock_guard, calls
    // into EffectManager, per-frame memcpy of the LED buffer, and (when
    // COLORDATA_WEB_SOCKET_ENABLED) calls into ESPAsyncWebServer. Match the
    // sibling SocketServer task, which does the same shape of work.
    return TaskConfig {
        "ColorData Loop",
        SOCKET_STACK_SIZE,
        COLORDATA_PRIORITY,
        COLORDATA_CORE,
        1500
    };
}

void IRAM_ATTR ColorStreamerService::Run()
{
    // Preview cadence is naturally bounded by the render task's frame rate.
    // The frame listener below wakes this task immediately for each rendered
    // frame, so there is no polling sleep or preview-specific fps cap in the
    // device-side streamer. The transports handle backpressure: SendColorData
    // skips when availableForWriteAll() is false, and the raw TCP path returns
    // Failed when the socket buffer is full.

    LEDViewer _viewer(NetworkPort::ColorServer);
    int       socket = -1;
    bool      wsListenersPresent = false;
    auto previewPacket = make_unique_psram<ColorDataPacket>();

    // ColorDataPacket::colors is fixed-size (NUM_LEDS, one channel's worth), so an
    // individual-strips topology with multiple channels needs a separately allocated,
    // concatenated buffer to preview every strip over the websocket. Grown on demand;
    // only used for that one case, so single-channel and matrix builds are unaffected.
    allocated_unique_ptr<CRGB[]> multiChannelPreviewBuffer;
    size_t multiChannelPreviewCapacity = 0;

    auto &effectManager = g_ptrSystem->GetEffectManager();
#if COLORDATA_WEB_SOCKET_ENABLED
    auto *webSocketServer =
        (g_ptrSystem && g_ptrSystem->HasWebSocketServer()) ? &g_ptrSystem->GetWebSocketServer() : nullptr;
#endif

    struct NotifyingFrameEventListener : public IFrameEventListener
    {
        explicit NotifyingFrameEventListener(TaskHandle_t taskHandle)
            : _taskHandle(taskHandle)
        {
        }

        void OnNewFrameAvailable() override
        {
            _newFrameAvailable.store(true);
            if (_wakeEnabled.load() && _taskHandle != nullptr)
                xTaskNotifyGive(_taskHandle);
        }

        bool CheckAndClearNewFrameAvailable()
        {
            return _newFrameAvailable.exchange(false);
        }

        void SetWakeEnabled(bool enabled)
        {
            _wakeEnabled.store(enabled);
        }

      private:
        TaskHandle_t _taskHandle = nullptr;
        std::atomic_bool _wakeEnabled{false};
        std::atomic_bool _newFrameAvailable{false};
    } frameEventListener(xTaskGetCurrentTaskHandle());

    effectManager.AddFrameEventListener(frameEventListener);

    // RAII guard: ensure we deregister the stack-local listener before Run()
    // returns, so EffectManager doesn't keep a dangling reference_wrapper if
    // this service is Stop()-ed and later restarted.  Claude found this!

    struct ListenerGuard
    {
        EffectManager&        mgr;
        IFrameEventListener&  listener;
        ~ListenerGuard() { mgr.RemoveFrameEventListener(listener); }
    } listenerGuard{ effectManager, frameEventListener };

    while (!ShouldShutdown())
    {
        while (!nd_network::IsWiFiConnected() && !ShouldShutdown())
            delay(250);

        if (ShouldShutdown())
            return;

        if (!_viewer.begin())
        {
            debugE("Unable to start color data server!");
            delay(1000);
            continue;
        }
        else
        {
            debugW("Started color data server!");
            break;
        }
    }

    while (!ShouldShutdown())
    {
        if (socket < 0)
            socket = _viewer.CheckForConnection();

        auto& graphics = effectManager.g();
        auto leds = graphics.leds;
        const auto activeLEDCount = graphics.GetLEDCount();

#if COLORDATA_WEB_SOCKET_ENABLED
        wsListenersPresent = webSocketServer && webSocketServer->HaveColorDataClients();
#else
        wsListenersPresent = false;
#endif
        const auto previewActive = (socket >= 0) || wsListenersPresent;
        frameEventListener.SetWakeEnabled(previewActive);

        if (frameEventListener.CheckAndClearNewFrameAvailable() && leds != nullptr)
        {
            if (previewActive)
            {
                previewPacket->header = COLOR_DATA_PACKET_HEADER;
                previewPacket->width  = graphics.GetMatrixWidth();
                previewPacket->height = graphics.GetMatrixHeight();
                memcpy(previewPacket->colors, leds, sizeof(CRGB) * activeLEDCount);

                // Prefer the websocket preview transport used by the local UI. The legacy raw TCP
                // preview socket remains available for external tools, but we do not drive both
                // transports simultaneously for the same frame.
#if COLORDATA_WEB_SOCKET_ENABLED
                if (wsListenersPresent)
                {
                    const auto& deviceConfig = g_ptrSystem->GetDeviceConfig();
                    const size_t channelCount = deviceConfig.GetChannelCount();

                    // Anything other than a clean uniform matrix (individual strips, or a mixed
                    // strip/matrix topology) with more than one active channel: concatenate every
                    // channel's own LED buffer (each is independently allocated - see
                    // SystemContainer::ApplyRuntimeConfiguration - so there's no aliasing to
                    // worry about) so the web UI can render one bar per channel instead of only
                    // ever seeing channel 0. Full per-channel-shape-aware preview rendering
                    // (matrix-shaped channels drawn as small grids) is a future improvement.
                    if (!deviceConfig.IsUniformMatrix() && channelCount > 1)
                    {
                        const size_t totalLEDCount = deviceConfig.GetActiveLEDCount();
                        if (totalLEDCount > multiChannelPreviewCapacity)
                        {
                            multiChannelPreviewBuffer = make_unique_psram<CRGB[]>(totalLEDCount);
                            multiChannelPreviewCapacity = totalLEDCount;
                        }

                        if (multiChannelPreviewBuffer)
                        {
                            size_t offset = 0;
                            for (size_t channel = 0; channel < channelCount && offset < totalLEDCount; channel++)
                            {
                                auto& channelGraphics = effectManager.g(channel);
                                const size_t channelLEDCount = std::min<size_t>(channelGraphics.GetLEDCount(), totalLEDCount - offset);
                                memcpy(multiChannelPreviewBuffer.get() + offset, channelGraphics.leds, sizeof(CRGB) * channelLEDCount);
                                offset += channelLEDCount;
                            }
                            webSocketServer->SendColorData(multiChannelPreviewBuffer.get(), offset);
                        }
                    }
                    else
                    {
                        webSocketServer->SendColorData(previewPacket->colors, activeLEDCount);
                    }
                }
                else
#endif
                if (socket >= 0)
                {
                    debugV("Sending color data packet");
                    const auto packetSize =
                        sizeof(previewPacket->header) +
                        sizeof(previewPacket->width) +
                        sizeof(previewPacket->height) +
                        sizeof(CRGB) * activeLEDCount;
                    const auto sendResult = _viewer.SendPacket(socket, previewPacket.get(), packetSize);
                    if (sendResult == LEDViewer::SendResult::Failed)
                    {
                        debugW("Error on color data socket, so closing");
                        close(socket);
                        socket = -1;
                    }
                }
            }
        }

        if (socket >= 0 || wsListenersPresent)
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
        else
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
    }

    if (socket >= 0)
        close(socket);
}
#endif // COLORDATA_SERVER_ENABLED
#endif // ENABLE_WIFI
