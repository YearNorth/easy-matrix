# EasyMatrix · remote control

From version 2.3.0 EasyMatrix answers remote controls (Bitfocus Companion, a script, a control panel) through **obs-websocket**, the one that comes with OBS (5.7.6 in OBS 33.0.1): requests of the vendor **`EasyMatrix`** and the event **`StateChanged`**. No new port and no other connection: obs-websocket's own, with its password. Without obs-websocket, or with its server off, EasyMatrix works as before.

The same contract as [QuickOverlay](https://github.com/YearNorth/quick-overlay/blob/main/docs/INTEGRATION.md#remote-control-obs-websocket) and [TimeManager](https://github.com/YearNorth/time-manager/blob/main/docs/INTEGRATION.md#remote-control-obs-websocket): the same `GetVersion`, `GetState`, `Prepare`, `Take`, answers, errors and event; EasyMatrix's `Discard` is their `Clear`.

Every request does what the matching click in the panel does, through the same code. What asks for a confirmation in the panel (deleting a preset), and saving presets, starting and stopping outputs, test patterns, the multiview and the canvases are not offered.

> **Security.** Whoever has the obs-websocket password can put outputs, presets and OBS's Program on air. Keep the password, and use obs-websocket on a trusted network only.

## Calling a request

A client connected and identified to obs-websocket sends `CallVendorRequest` (request opcode 6):

```json
{"op":6,"d":{"requestType":"CallVendorRequest","requestId":"1",
 "requestData":{"vendorName":"EasyMatrix","requestType":"RecallPreset","requestData":{"id":"<preset id>"}}}}
```

and gets back (opcode 7) EasyMatrix's answer in `responseData.responseData`:

```json
{"op":7,"d":{"requestType":"CallVendorRequest","requestId":"1","requestStatus":{"result":true,"code":100},
 "responseData":{"vendorName":"EasyMatrix","requestType":"RecallPreset","responseData":{"ok":true}}}}
```

A request EasyMatrix does not have, or EasyMatrix not loaded, is answered by obs-websocket itself with `requestStatus.result` false (code 600, resource not found).

## Requests

| Request | Data | Answer, besides `ok` |
| --- | --- | --- |
| `GetVersion` | — | `api` (1), `version` (EasyMatrix's, e.g. `2.3.0`) |
| `GetState` | — | the state (below) |
| `Prepare` | `id` | — As **Load into Preview**: Preview on, the preset prepared for the next TAKE, nothing on air changes. |
| `Take` | `id`, optional | — Without `id`: the panel's TAKE, what is prepared (Preview only). With `id`: that preset on air, as its click in Direct; in Preview it is prepared and taken at once, with the TAKE's transition. |
| `Discard` | — | — As **Discard**: what was prepared is forgotten. Nothing prepared: nothing to do, `ok` true. |
| `RecallPreset` | `id` | — The click on a preset: on air in Direct, prepared in Preview. |
| `Route` | `output`, `input` | — The click on a crosspoint: in Direct on air with the chosen transition, in Preview prepared. `program` is **Follow Program**. The **Black** row is not offered. An output in a canvas routes the whole canvas. |
| `RouteProgram` | `scene` | — The click in the **PGM** column: an OBS scene on Program, or prepared in Preview. Only with the column on. |
| `SetMode` | `mode`: `direct` or `preview` | — The Direct and Preview buttons. Changing mode forgets what was prepared, as in the panel. |
| `SetFreeze` | `output`, `frozen` (true or false) | — The freeze of an output: it holds its last frame while routes, presets and TAKEs go on behind it; `false` shows what is on air now, through the TAKE's transition. On a canvas, its whole canvas. Only on a running output. |

The ids come from the state: a preset's `id` is **stable**, it stays when the preset is saved again, so a button made for it keeps working (presets saved before 2.3.0 get theirs, the same at every load). Outputs, inputs and scenes are named by EasyMatrix's and OBS's own ids, which stay when they are renamed.

## State

```json
{"api":1,"mode":"preview","pendingTake":true,"transition":"",
 "outputs":[{"id":"<output id>","name":"LED centrale","running":true,
   "onAir":{"input":"<input id>","black":false},"next":{"input":"","black":true},"frozen":false,"canvas":""}],
 "inputs":[{"id":"program","name":"Follow Program","kind":"program"},{"id":"<uuid>","name":"Camera 1","kind":"source"}],
 "presets":[{"id":"<preset id>","name":"Talk 1","active":false,"prepared":true,
   "title":{"id":"<QuickOverlay item id>","name":"Luca Verdi"},"cue":{"id":"<CuePlayer cue id>","name":"1 Opening"}}],
 "program":{"column":true,"scene":"<scene uuid>","next":""}}
```

- `mode`: `direct` or `preview`. `pendingTake`: in Preview, something waits for the TAKE. `transition`: the TAKE's transition chosen in the panel, empty for Follow Program.
- `outputs`, in the panel's order, without the control room's screens: `running` (showing on its screen, window or network), `onAir` and `next` (only when something is prepared for it), each with `input` and `black` (an output can be black from the panel or a preset; `input` is then empty); `frozen`; `canvas`, the id of its canvas or empty.
- `inputs`: Follow Program, then OBS's scenes and sources and EasyMatrix's custom scenes (`kind` `scene`, `source`, `wide`).
- `presets`: `active` (the routes on air are this preset), `prepared` (the next TAKE puts it on air), and the QuickOverlay `title`, TimeManager `timer` and CuePlayer `cue` it puts on air, each only when it has one.
- A field with nothing in it is left out, never `null`: obs-websocket carries the state through OBS's own data, which has no null.
- `program`: whether the PGM column is on, the scene on Program and the one prepared or waiting for OBS's transition (empty when none).

## Answers and errors

Every answer has `ok`. When it is false it also has `error`, one of these fixed codes:

| `error` | When |
| --- | --- |
| `unknown-id` | No preset, output, input or scene has that id. |
| `invalid-data` | Data missing or wrong: no `id`, an empty `id`, `Route` without `output` or with no `input` (Black), a `mode` other than `direct` and `preview`, `SetFreeze` without `frozen`. |
| `not-available` | Nothing the panel would do: `Take` without `id` in Direct or with nothing prepared, `RouteProgram` with the PGM column off, `SetFreeze` on an output that is not running; or OBS is closing. |
| `busy` | OBS's interface did not answer within 2 seconds (for example while it loads a scene collection). Nothing was done; the request can be sent again. |

## Event

`StateChanged`, with the whole state (as `GetState`, without `ok`), arrives as obs-websocket's `VendorEvent` with `vendorName` `EasyMatrix`. The client must subscribe to the **Vendors** events (`eventSubscriptions` includes `1 << 9`):

```json
{"op":5,"d":{"eventType":"VendorEvent","eventIntent":512,
 "eventData":{"vendorName":"EasyMatrix","eventType":"StateChanged","eventData":{"api":1,"mode":"direct","outputs":[…],…}}}}
```

It is sent at every change (routes, TAKE, Discard, mode, freeze, presets and their marks, outputs and inputs added, removed or renamed, the PGM column), at most once every 100 ms: the changes of a burst arrive as one event with the last state. A change that leaves the state as it was sends nothing. There is no event for a transition's progress.

## Threads

obs-websocket runs each request on a thread of its own pool. EasyMatrix carries it to OBS's interface thread, where the panel lives, and waits for it, for 2 seconds at most (`busy` after that). At OBS's exit the requests are removed before the controller shuts down, and a request already on its way answers `not-available`: obs-websocket waits for its requests while OBS closes, so none may wait for the interface then.

## Release check

`node scripts/remote-test.mjs` (Node 22 or later) calls every request and checks the answers, the errors and the event against a real OBS. It asks for the obs-websocket password and works on the scene collection open in OBS: it needs at least one output and two presets, changes routes and recalls presets, so run it on a test collection, never during a show. The mode and every output's route on air are put back as they were at the end, except an output that was black, which it names; a preset's title, timer and cue, if it has them, go on air and stay so.
