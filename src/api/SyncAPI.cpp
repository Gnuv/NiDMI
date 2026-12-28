#include "APICommon.h"
#include "../sync/SharedClock.h"
#include "../sync/CardBeacon.h"
#include "../audio/AudioEngine.h"
#include "../audio/I2sOut.h"
#include "../osc/OSCManager.h"

/* The shared clock (nidmi PROPOSITION_HORLOGE.md): what this card estimates of the master's time.
 *
 *   GET /api/sync   state (none · locking · locked · holdover), the master's session, beacons
 *                   received and lost, the offset, the drift (ppm), the fit's residual, the spread
 *                   of the last second, the lead the master asks for, the timeline it announces.
 *
 * Read only: nothing is computed here, the loop keeps it up to date. Never polled by the app. */
void setupSyncAPI(AsyncWebServer& server) {
    server.on("/api/sync", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", SharedClock::statusJson());
    });
    /* WHERE THE LATENCY IS (MESURES §527): the output's, the dated OSC's and how unevenly it comes, the lead the sound
     * takes on the clock. Read when the page Latence is shown or asks again, never polled. */
    server.on("/api/latency", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json",
            "{\"output_ms\":" + String(I2sOut::latencyMs()) + ",\"wanted_ms\":" + String(AudioEngine::latencyWanted())
            + ",\"block_ms\":" + String(120000.0f / I2sOut::sampleRate(), 2) + ",\"starved\":" + String(AudioEngine::starved())
            + ",\"sync\":" + (AudioEngine::clockLeadUs() ? "true" : "false") + ",\"clock\":" + String((int)SharedClock::state())
            + ",\"osc\":" + OSCManager::timingJson() + "}");
    });
    /* The card's beacon (MESURES §477): the servers that call it, and what it sent. Read only. */
    server.on("/api/beacon", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", CardBeacon::statusJson());
    });
}
