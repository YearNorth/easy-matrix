// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
#pragma once
// EasyMatrix from a remote control (Bitfocus Companion, a script): requests of the vendor
// "EasyMatrix" on obs-websocket, and the event StateChanged. A thin layer, the same as
// QuickOverlay's and TimeManager's: every request does what the panel's click does, through the
// controller. The requests, their data, answers and errors are in docs/INTEGRATION.md; the
// contract shared with the other plugins is in the plan, section 4.6.
//
// obs-websocket runs a request on a thread of its own pool. The request is carried to the
// controller's (OBS's UI) thread and waited for, but never for long: at OBS's exit obs-websocket
// waits for its pool on the UI thread (WebSocketServer::Stop), so an endless wait here would hang
// OBS. Without obs-websocket, or with it off, EasyMatrix works as before.

namespace matrix {
class MatrixController;
namespace remote {
// At load: the controller the requests act on; the event follows its changes.
void install(MatrixController *controller);
// From obs_module_post_load(), as obs-websocket-api.h asks: registers the vendor and its requests.
void registerVendor();
// At OBS's exit, before the controller shuts down and while obs-websocket is still loaded: the
// requests are removed, the event stops, and a request already on its way answers not-available.
// unregister false at module unload, when obs-websocket may be gone already.
void shutdown(bool unregister);
} // namespace remote
} // namespace matrix
