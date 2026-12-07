#!/usr/bin/env node
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
//
// Release check of EasyMatrix's remote commands: every request of the vendor "EasyMatrix" and the
// StateChanged event, against a real OBS through obs-websocket (docs/INTEGRATION.md).
// Node 22 or later (its built-in WebSocket), no packages.
//
//   node scripts/remote-test.mjs [--host 127.0.0.1] [--port 4455]
//
// The obs-websocket password is asked for (hidden), or read from OBS_WS_PASSWORD; nothing is
// stored. The test changes routes, recalls presets and switches between Diretta and Preview: run
// it on a test scene collection with at least one output and two presets, never during a show.
// The mode and every output's route on air are put back as they were at the end, except an output
// that was black (black is not offered remotely: the test says which); a preset's title,
// timer and cue, if it has them, go on air and stay so. Exit code 0 when every check passes.

import { createHash } from 'node:crypto';
import { stdin, stdout, env, argv, exit } from 'node:process';

const args = Object.fromEntries(argv.slice(2).reduce((pairs, a, i, all) => (a.startsWith('--') ? [...pairs, [a.slice(2), all[i + 1]]] : pairs), []));
const host = args.host || '127.0.0.1';
const port = args.port || '4455';

let failures = 0;
const check = (ok, what) => {
	console.log(`${ok ? 'PASS' : 'FAIL'} ${what}`);
	if (!ok) failures++;
};
const sleep = ms => new Promise(r => setTimeout(r, ms));
const sha256 = text => createHash('sha256').update(text).digest('base64');

function askPassword() {
	if (env.OBS_WS_PASSWORD !== undefined) return Promise.resolve(env.OBS_WS_PASSWORD);
	return new Promise(resolve => {
		stdout.write('obs-websocket password (empty if none): ');
		let typed = '';
		stdin.setRawMode?.(true);
		stdin.resume();
		stdin.setEncoding('utf8');
		const onData = chunk => {
			for (const ch of chunk) {
				if (ch === '\r' || ch === '\n') {
					stdin.setRawMode?.(false);
					stdin.pause();
					stdin.off('data', onData);
					stdout.write('\n');
					return resolve(typed);
				}
				if (ch === '\u0003') exit(130);
				if (ch === '\u007f') typed = typed.slice(0, -1);
				else typed += ch;
			}
		};
		stdin.on('data', onData);
	});
}

// ---- obs-websocket 5 protocol: Hello 0, Identify 1, Identified 2, Event 5, Request 6, RequestResponse 7.
const socket = new WebSocket(`ws://${host}:${port}`);
const pending = new Map();
const events = []; // {at, type, data} of EasyMatrix's StateChanged
let nextId = 1;
let identified;
const ready = new Promise(r => (identified = r));

socket.addEventListener('message', async message => {
	const { op, d } = JSON.parse(message.data);
	if (op === 0) {
		const identify = { rpcVersion: 1, eventSubscriptions: 1 << 9 }; // Vendors only
		if (d.authentication) {
			const password = await askPassword();
			identify.authentication = sha256(sha256(password + d.authentication.salt) + d.authentication.challenge);
		}
		socket.send(JSON.stringify({ op: 1, d: identify }));
	} else if (op === 2) {
		identified();
	} else if (op === 5 && d.eventType === 'VendorEvent' && d.eventData.vendorName === 'EasyMatrix') {
		events.push({ at: Date.now(), type: d.eventData.eventType, data: d.eventData.eventData });
	} else if (op === 7 && pending.has(d.requestId)) {
		pending.get(d.requestId)(d);
		pending.delete(d.requestId);
	}
});
socket.addEventListener('close', e => {
	if (!done) {
		console.log(`Connection closed (${e.code} ${e.reason || ''}): wrong password, or obs-websocket off?`);
		exit(2);
	}
});
socket.addEventListener('error', () => {
	console.log(`Cannot connect to ws://${host}:${port}: is OBS open with obs-websocket on?`);
	exit(2);
});

// A vendor request; resolves to EasyMatrix's answer ({ok, error?, ...}), or to obs-websocket's
// own status when the request did not reach EasyMatrix.
function call(requestType, requestData) {
	const requestId = String(nextId++);
	socket.send(JSON.stringify({ op: 6, d: { requestType: 'CallVendorRequest', requestId, requestData: { vendorName: 'EasyMatrix', requestType, ...(requestData ? { requestData } : {}) } } }));
	return new Promise(resolve =>
		pending.set(requestId, d => resolve(d.requestStatus.result ? d.responseData.responseData : { status: d.requestStatus })));
}

async function eventAfter(since, test, timeoutMs = 1500) {
	const end = Date.now() + timeoutMs;
	while (Date.now() < end) {
		const e = events.find(e => e.at >= since && test(e.data));
		if (e) return e;
		await sleep(20);
	}
	return null;
}
async function error(type, data, code, what) {
	const r = await call(type, data);
	check(r.ok === false && r.error === code, `${what}: ${r.error}`);
}

const outputIn = (state, id) => state.outputs.find(o => o.id === id);
const presetIn = (state, id) => state.presets.find(p => p.id === id);

let done = false;
await ready;
console.log(`Connected to obs-websocket at ${host}:${port}`);

// ---- Version and state
const version = await call('GetVersion');
if (version.status) {
	console.log(`EasyMatrix does not answer (${version.status.code} ${version.status.comment}): is the plugin loaded?`);
	exit(2);
}
check(version.ok === true && version.api === 1 && typeof version.version === 'string', `GetVersion: api ${version.api}, version ${version.version}`);
const before = await call('GetState');
check(before.ok === true && before.api === 1 && ['direct', 'preview'].includes(before.mode) && typeof before.pendingTake === 'boolean' &&
	Array.isArray(before.outputs) && Array.isArray(before.inputs) && Array.isArray(before.presets) && typeof before.program?.column === 'boolean',
	'GetState: ok, api, mode, pendingTake, outputs, inputs, presets, program');
check(before.inputs.some(i => i.id === 'program' && i.kind === 'program'), 'GetState: Follow Program is an input');
check(before.presets.every(p => /^[0-9a-f-]{36}$/.test(p.id) && typeof p.active === 'boolean' && typeof p.prepared === 'boolean'),
	'GetState: every preset has a stable id, active and prepared');
if (before.outputs.length < 1 || before.presets.length < 2) {
	console.log('The test needs at least one output and two presets: add them in the panel, on a test scene collection.');
	socket.close();
	exit(2);
}
const out = before.outputs[0];
const presetA = before.presets[0];
const presetB = before.presets[1];
const onAirInput = o => (o.onAir.black ? '' : o.onAir.input);
// An input other than what the output shows, so that a route is a change.
const other = before.inputs.find(i => i.id !== onAirInput(out)).id;
// Black cannot be routed remotely: an output black before the test is left on what the presets put there.
const blackBefore = before.outputs.filter(o => !onAirInput(o));
console.log(`Test output: "${out.name}" (${out.id}); input "${before.inputs.find(i => i.id === other).name}"; presets "${presetA.name}", "${presetB.name}"`);

// ---- Mode
let since = Date.now();
check((await call('SetMode', { mode: 'preview' })).ok === true, 'SetMode preview: ok');
let state = await call('GetState');
check(state.mode === 'preview', 'SetMode preview: the state says preview');
if (before.mode !== 'preview') check(!!(await eventAfter(since, s => s.mode === 'preview')), 'StateChanged: preview');
check((await call('SetMode', { mode: 'preview' })).ok === true, 'SetMode preview again: ok, nothing to do');

// ---- Route, Discard, TAKE in Preview
check((await call('Discard')).ok === true, 'Discard: ok');
await error('Take', undefined, 'not-available', 'Take without id, nothing prepared');
check((await call('Route', { output: out.id, input: other })).ok === true, 'Route in Preview: ok');
state = await call('GetState');
check(outputIn(state, out.id).next?.input === other && state.pendingTake === true && onAirInput(outputIn(state, out.id)) === onAirInput(out),
	'Route in Preview: prepared, on air unchanged');
check((await call('Discard')).ok === true, 'Discard with something prepared: ok');
state = await call('GetState');
check(outputIn(state, out.id).next === undefined && state.pendingTake === false, 'Discard: nothing prepared');
await call('Route', { output: out.id, input: other });
since = Date.now();
check((await call('Take')).ok === true, 'Take without id: ok');
check(!!(await eventAfter(since, s => outputIn(s, out.id)?.onAir.input === other && !outputIn(s, out.id).onAir.black)),
	'StateChanged: the route on air after TAKE');

// ---- Presets in Preview
check((await call('Prepare', { id: presetA.id })).ok === true, 'Prepare: ok');
state = await call('GetState');
check(state.mode === 'preview' && (presetIn(state, presetA.id).prepared || presetIn(state, presetA.id).active),
	'Prepare: Preview, the preset prepared (or on air already)');
check((await call('Take', { id: presetB.id })).ok === true, 'Take with a preset id in Preview: ok');
await sleep(200);
state = await call('GetState');
check(presetIn(state, presetB.id).active === true && state.pendingTake === false, 'Take with id: the preset on air, nothing left prepared');

// ---- Diretta
check((await call('SetMode', { mode: 'direct' })).ok === true, 'SetMode direct: ok');
check((await call('RecallPreset', { id: presetA.id })).ok === true, 'RecallPreset in Diretta: ok');
state = await call('GetState');
check(state.mode === 'direct' && presetIn(state, presetA.id).active === true, 'RecallPreset in Diretta: the preset on air');
await error('Take', undefined, 'not-available', 'Take without id in Diretta');
check((await call('Route', { output: out.id, input: other })).ok === true, 'Route in Diretta: ok');
state = await call('GetState');
check(outputIn(state, out.id).onAir.input === other && outputIn(state, out.id).next === undefined, 'Route in Diretta: on air at once');

// ---- Freeze and Program
if (out.running) {
	check((await call('SetFreeze', { output: out.id, frozen: true })).ok === true, 'SetFreeze true: ok');
	check(outputIn(await call('GetState'), out.id).frozen === true, 'SetFreeze true: frozen');
	check((await call('SetFreeze', { output: out.id, frozen: false })).ok === true, 'SetFreeze false: ok');
	check(outputIn(await call('GetState'), out.id).frozen === false, 'SetFreeze false: no longer frozen');
} else {
	await error('SetFreeze', { output: out.id, frozen: true }, 'not-available', `SetFreeze of "${out.name}", not running`);
	check((await call('SetFreeze', { output: out.id, frozen: false })).ok === true, 'SetFreeze false, not frozen: ok, nothing to do');
}
const scene = before.program.scene || before.inputs.find(i => i.kind === 'scene')?.id;
if (before.program.column && before.program.scene) {
	check((await call('RouteProgram', { scene: before.program.scene })).ok === true, 'RouteProgram of the scene on Program: ok, nothing to do');
	await error('RouteProgram', { scene: 'no-such-scene' }, 'unknown-id', 'RouteProgram of an unknown scene');
} else if (!before.program.column && scene) {
	await error('RouteProgram', { scene }, 'not-available', 'RouteProgram with the PGM column off');
} else {
	console.log('SKIP RouteProgram: no scene, or the PGM column on with nothing on Program');
}

// ---- Events: a burst of changes gives at most one event every ~100 ms, the last one exact
await sleep(200);
since = Date.now();
for (const mode of ['preview', 'direct', 'preview', 'direct', 'preview', 'direct', 'preview']) await call('SetMode', { mode });
await sleep(400);
const burst = events.filter(e => e.at >= since && e.type === 'StateChanged');
const gaps = burst.slice(1).map((e, i) => e.at - burst[i].at);
check(burst.length >= 1 && burst.length <= 7, `StateChanged: ${burst.length} event(s) for 7 changes`);
check(gaps.every(g => g >= 80), `StateChanged: at least ~100 ms apart (${gaps.join(', ') || 'one event'})`);
check(burst.length > 0 && burst[burst.length - 1].data.mode === 'preview', 'StateChanged: the last one carries the last state');
check(burst.every(e => e.data.api === 1 && Array.isArray(e.data.outputs) && Array.isArray(e.data.presets)), 'StateChanged: the same fields as GetState');

// ---- Errors
await error('Prepare', { id: 'no-such-preset' }, 'unknown-id', 'Prepare of an unknown id');
await error('Take', { id: 'no-such-preset' }, 'unknown-id', 'Take of an unknown id');
await error('RecallPreset', { id: 'no-such-preset' }, 'unknown-id', 'RecallPreset of an unknown id');
await error('Route', { output: 'no-such-output', input: other }, 'unknown-id', 'Route to an unknown output');
await error('Route', { output: out.id, input: 'no-such-input' }, 'unknown-id', 'Route of an unknown input');
await error('Prepare', {}, 'invalid-data', 'Prepare without id');
await error('Take', { id: '' }, 'invalid-data', 'Take with an empty id');
await error('Route', { output: out.id }, 'invalid-data', 'Route without input');
await error('Route', { output: out.id, input: '' }, 'invalid-data', 'Route to Black (not offered)');
await error('SetMode', { mode: 'other' }, 'invalid-data', 'SetMode with an unknown mode');
await error('SetFreeze', { output: out.id }, 'invalid-data', 'SetFreeze without frozen');
await error('SetFreeze', { output: 'no-such-output', frozen: false }, 'unknown-id', 'SetFreeze of an unknown output');
const unknown = await call('NoSuchRequest');
check(!!unknown.status && unknown.status.result === false, `An unknown request: obs-websocket answers ${unknown.status?.code}`);

// ---- Back to how it was: every output's route on air, then the mode
await call('SetMode', { mode: 'direct' });
for (const o of before.outputs) if (onAirInput(o)) await call('Route', { output: o.id, input: onAirInput(o) });
if (before.mode === 'preview') await call('SetMode', { mode: 'preview' });
const after = await call('GetState');
check(after.mode === before.mode && before.outputs.every(o => !onAirInput(o) || onAirInput(outputIn(after, o.id)) === onAirInput(o)),
	'Put back: the mode and every route on air as they were');
for (const o of blackBefore)
	console.log(`NOTE "${o.name}" was black: black is not offered remotely, it shows what the test left (set it back in the panel)`);

done = true;
socket.close();
console.log(`${failures ? 'FAILED' : 'OK'}: ${failures} failure(s)`);
exit(failures ? 1 : 0);
