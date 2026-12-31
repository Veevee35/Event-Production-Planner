// Fault injection at the Planner UI, timecode decoders and show-bridge adapter.
// No device SDKs, hardware output, camera access or network connections.
'use strict';
const assert = require('node:assert/strict');
const {JSDOM} = require('jsdom');
const {readFileSync} = require('node:fs');
const {setImmediate: settle} = require('node:timers/promises');
const bridge = require('../ShowServer/showbridge64.cjs');
const hw = require('../ShowPlanner/hardware64.js');

async function switcher() {
  const calls = [];
  const me = {programInput:1, previewInput:2};
  const other = {programInput:3, previewInput:4};
  const device = {
    state:{video:{mixEffects:[other, me]}, inputs:{1:{longName:'Wide'}, 2:{longName:'Close'}, 3:{longName:'Wide'}}},
    async cut(index) {
      calls.push(index);
      [me.programInput, me.previewInput] = [me.previewInput, me.programInput];
    },
    async changePreviewInput(...args) { calls.push(args); }
  };
  const options = {write:true, me:1};
  const cue = {pgm:1, pvw:2, button:'Cut'};
  const apply = (cmd, opts={}) => bridge.switchCommand(device, {...options, ...opts}, null, {...cue, ...cmd});
  await assert.rejects(apply({}, {me:0}), /changed/);
  await assert.rejects(apply({}, {write:false}), /disabled/);
  await assert.rejects(apply({button:'Preview', input:99}), /unavailable/);
  await assert.rejects(apply({button:'Preview', input:-1}), /Invalid input/);
  device.state.video.mixEffects.pop();
  assert.equal(bridge.snapshot(device, options).writable, false);
  await assert.rejects(apply({}), /disabled/);
  assert.deepEqual(calls, []);
  device.state.video.mixEffects.push(me);
  await apply({});
  await assert.rejects(apply({}), /changed/); // No stale second cut after the bus swap.
  assert.deepEqual(calls, [1]);
  const tally = bridge.snapshot(device, options);
  assert.deepEqual([tally.program, tally.preview], ['Close', 'Wide']);
  assert.deepEqual(other, {programInput:3, previewInput:4});
  const state = {slots:{Bridge:tally, Surface:{mic:true}}};
  assert.equal(bridge.statusForCompanion(state).program, 'Close');
  assert.equal(bridge.statusForCompanion(state).armed, true);
  delete state.slots.Surface;
  assert.equal(bridge.statusForCompanion(state).armed, false);
  assert.equal(bridge.statusForCompanion(state).mic, false);
  delete state.slots.Bridge;
  assert.equal(bridge.statusForCompanion(state).program, '');
}

function controls() {
  const address = '/trial/hold';
  const map = {[address]:'Hold'};
  const f = bridge.stringOSC;
  const packet = Buffer.concat([f(address), f(',f'), Buffer.from([63,128,0,0])]);
  assert.deepEqual(bridge.buttonOSC(packet, map), {button:'Hold',path:address});
  for (const invalid of [packet.subarray(0,-1), Buffer.concat([packet,packet]),
      Buffer.concat([f('/trial/go'),f(',f'),packet.subarray(-4)]),
      Buffer.concat([packet.subarray(0,-4), Buffer.alloc(4)])])
    assert.equal(bridge.buttonOSC(invalid, map), undefined);
  const a = {duration:60, digest:'same', playing:true, position:10, age:10};
  const check = b => hw.players({A:a, B:b}, 40);
  assert.equal(check({...a, position:10.04}).ready, true);
  for (const b of [undefined, {...a, position:10.041}, {...a, error:'Lost signal'}, {...a, playing:false},
      {...a, digest:'different'}, {...a, duration:65}])
    assert.equal(check(b).ready, false);
  assert.equal(check({...a, position:9.9, age:110}).ready, true);
}

function timecode() {
  const values = [];
  const midi = hw.mtc(x => values.push(x.time));
  const packet = [0,16,32,48,64,80,97,114];
  for (const value of [...packet.slice(0,4), ...packet.slice(5), ...packet.toReversed()]) midi([0xf1,value]);
  assert.deepEqual(values, []);
  for (const value of packet) midi([0xf1,value]);
  assert.deepEqual(values, ['01:00:00:00']);
  // Biphase mark encoding at 25 fps, 48 kHz. Insert a truncated frame and
  // a silent gap, then require fresh sync across arbitrary read boundaries.
  const decoded = [];
  const feed = hw.ltc(48000, 1, x => decoded.push(x.time));
  let sign = 1;
  function frame(n) {
    const samples = [];
    const bits = n.toString(2).padStart(4,'0').split('').reverse().join('') + '0'.repeat(60) + '0011111111111101';
    for (const bit of bits) {
      sign *= -1;
      samples.push(...Array(12).fill(sign));
      if (bit === '1') sign *= -1;
      samples.push(...Array(12).fill(sign));
    }
    return samples;
  }
  const signal = [...frame(1), ...frame(2).slice(0,555), ...Array(4800).fill(0),
                  ...frame(3), ...frame(4), ...frame(5), -sign];
  for (let i=0; i<signal.length; i+=127) feed(signal.slice(i,i+127));
  assert.equal(decoded[0], '00:00:00:01');
  assert.ok(!decoded.includes('00:00:00:02'));
  assert.deepEqual(decoded.slice(-2), ['00:00:00:04','00:00:00:05']);
}

async function routing() {
  const dom = new JSDOM('<main></main>', {runScripts:'outside-only', pretendToBeVisual:true});
  const {window} = dom;
  const page = window.document.querySelector('main');
  const canvas = Object.fromEntries(['beginPath','closePath','moveTo','lineTo','stroke','strokeRect','fillText','fillRect','arc','fill','quadraticCurveTo']
    .map(name => [name, () => {}]));
  window.HTMLCanvasElement.prototype.getContext = () => canvas;
  window.eval(readFileSync(require.resolve('../ShowPlanner/broadcast65.js'), 'utf8'));
  const room = {session:'room-1', room:'Bench', router:'A', routers:[{id:'A',name:'Desk'}], cameras:[],
    senders:['Wide', 'Close'], screens:['left','right'].map((id,i) =>
      ({id, name:'Wall', kind:'LED', route:'Program', expected:'route-' + id, locked:!i, mapped:true}))};
  const requests = [], errors = [];
  let confirm;
  const ctx = {ui:{}, db:{}, show:{id:'trial'}, esc:String, toast:msg => errors.push(msg),
    confirmAction:(title, label, action) => {confirm = action;},
    call:async (route, req) => {
      assert.equal(route, 'broadcast65');
      requests.push({...req});
      return structuredClone(room);
    }};
  function button(label, target=page) {
    const b = Array.from(target.querySelectorAll('button')).find(el => el.textContent === label);
    assert.ok(b, 'Missing ' + label + ' ' + page.querySelector('[role=status]')?.textContent + ' ' + errors.join(', '));
    return b;
  }
  async function scan() { button('Scan network').click(); await settle(); }
  try {
    window.TSAVBroadcast65.render(ctx, page, 'ndi65');
    await settle();
    assert.equal(page.querySelector('tbody tr').querySelector('button'), null);
    const selector = page.querySelector('[data-bc=sender]');
    selector.value = 'Close';
    selector.dispatchEvent(new window.Event('change'));
    button('Patch NDI').click();
    await settle();
    assert.deepEqual(requests.map(x => x.op), ['scan']);
    confirm();
    await settle();
    assert.deepEqual(requests.at(-1), {op:'patch', router:'A', session:'room-1', target:'right',
                                      expected:'route-right', sender:'Close'});
    room.senders = [];
    room.screens[1].signal = 'Offline';
    await scan();
    assert.equal(button('Patch NDI').disabled, true);
    assert.match(page.textContent, /Offline/);
    room.senders = ['Wide'];
    room.screens[1].signal = 'Playing';
    await scan();
    assert.equal(button('Patch NDI').disabled, false);
    assert.match(page.textContent, /Playing/);
    button('Follow Program').click();
    await settle();
    page.replaceChildren();
    confirm();
    await settle();
    assert.equal(requests.some(x => x.op === 'follow'), false, 'Old view accepted a route change');

    const cam = {id:'wide', name:'Wide', eye:[0,0,100], forward:[1,0,0], right:[0,1,0], up:[0,0,1], fov:40};
    Object.assign(room, {program:'wide', preview:'close', position:0, buses:[],
      people:[{id:'stage',name:'Speaker',feet:[1650,0,0]}],
      cameras:[cam, {...cam,id:'close',name:'Close',fov:16}, {...cam,id:'away',name:'Away',forward:[-1,0,0]}]});
    window.TSAVBroadcast65.render(ctx, page, 'director65');
    await settle();
    button('Pause tracking').click();
    assert.equal(button('Preview').disabled, true, 'Off-frame shot should be disabled');
    button('Review cut').click();
    await settle();
    assert.equal(requests.at(-1).op, 'track');
    confirm();
    await settle();
    assert.deepEqual(requests.at(-1), {op:'cut',session:'room-1',router:'A',camera:'close',
                                    program:'wide',preview:'close'});
    assert.deepEqual(errors, []);
  } finally {
    page.replaceChildren();
    window.close();
  }
}

(async () => {
  await switcher();
  controls();
  timecode();
  await routing();
  console.log('Simulated ATEM, Companion status, OSC, player failover readiness, MIDI/LTC, NDI routing and camera confirmation passed. No physical outputs.');
})().catch(error => { console.error(error); process.exitCode = 1; });
