#pragma once

#include <Arduino.h>

// Async web server scaffolding.
//
// Lives behind the WB_ASYNC_WEB compile flag (default 0). When the
// flag is 0 this header is a no-op — the begin()/loop() bodies are
// empty stubs and the sync WebServer in web.cpp continues to
// serve everything on port 80.
//
// When the flag is 1, an `AsyncWebServer` instance starts on port
// 8081 alongside the existing sync server on port 80. During the
// migration window each route migrates one-by-one to the async
// server; when all 40 routes are migrated, the port-80 sync server
// is retired and the async server moves to port 80. See
// The full route-by-route migration plan is tracked outside this file.
//
// Threading: the AsyncWebServer dispatches handlers on the AsyncTCP
// task (a dedicated FreeRTOS task), NOT the main loop. Handlers
// MUST NOT touch PubSubClient directly; cross-task vendor access
// goes through the evseLink async queue.

namespace web_async {

// Initialise the async server when WB_ASYNC_WEB is non-zero. Safe
// to call when the flag is 0 — body compiles to a no-op stub.
// Call AFTER WiFi has GOT_IP (net::begin() returns true) so the
// TCP listener can actually bind.
void begin();

}  // namespace web_async
