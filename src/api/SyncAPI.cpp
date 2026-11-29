#include "APICommon.h"
#include "../sync/SharedClock.h"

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
}
