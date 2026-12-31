// Two independent planner merge clients. Default to this PC's disposable temp folder.
'use strict';
const assert = require('node:assert/strict');
const {spawn, spawnSync} = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {randomUUID} = require('node:crypto');
const {setTimeout: delay} = require('node:timers/promises');
const team = require('../ShowPlanner/team.js');
const [mode, directory, ...extra] = process.argv.slice(2);
if (extra.length || (mode && !(directory && ['--host', '--peer', '--local-peer'].includes(mode))))
  throw Error('Usage: node shared-recovery.cjs [--host disposable-folder | --peer trial-directory]');
const peer = mode === '--peer' || mode === '--local-peer';
const local = !mode || mode === '--local-peer';
const root = path.resolve(directory || os.tmpdir());
const folder = peer ? root : path.join(root, 'epp-trial-' + randomUUID().replaceAll('-', ''));
const file = name => path.join(folder, name);
const write = (name, data = '') => fs.writeFileSync(file(name), data, {flag:'wx'});
const read = name => JSON.parse(fs.readFileSync(file(name), 'utf8'));
const base = {shows:[{id:'trial', name:'Hall', notes:'Original', client:'Unassigned'}], stock:[]};
const id = 'qa';

async function wait(name) {
  const end = Date.now() + (local ? 15000 : 180000);
  while (!fs.existsSync(file(name))) {
    if (Date.now() > end) throw Error('Timed out waiting for ' + name);
    await delay(50);
  }
}

function call(route, request) {
  assert.equal(route, 'desk/team');
  const result = spawnSync(process.env.PYTHON || 'python', ['-B', path.join(__dirname, 'shared_io.py'), folder],
    {input:JSON.stringify(request), encoding:'utf8', timeout:40000, windowsHide:true});
  if (result.error) throw result.error;
  if (request.action === 'crash') {
    assert.equal(result.status, 75, result.stderr);
    return;
  }
  assert.equal(result.status, 0, result.stderr);
  const response = JSON.parse(result.stdout);
  if (response.status) throw Object.assign(Error('Workspace revision changed'), response);
  return response;
}
const load = () => call('desk/team', {action:'load'});
function update(snapshot, fields) {
  return {...snapshot.db, shows:[{...snapshot.db.shows[0], ...fields}]};
}
function save(snapshot, db) {
  return team.write(call, id, snapshot.tag, db, snapshot.db, data => {
    team.validate(data);
    return data;
  });
}

async function runPeer() {
  assert.match(path.basename(folder), /^epp-trial-[a-f0-9]{32}$/);
  assert.ok(fs.existsSync(file('trial.v1')));
  write('peer.joined');
  const first = load();
  assert.deepEqual(first.db, base);
  write('peer.ready');
  await wait('host.first');
  // Same original revision. A stale save must re-read and merge the independent fields.
  const merged = await save(first, update(first, {client:'Peer'}));
  const second = load();
  assert.equal(second.tag, merged.tag);
  assert.deepEqual(second.db, update(first, {client:'Peer', notes:'Host'}));
  write('peer.merged');
  await wait('host.second');
  const mine = update(second, {name:'Peer edit'});
  await assert.rejects(save(second, mine), {status:409, message:/Both operators edited/});
  // Model the prompted working-copy export. The UI requires the operator to choose it.
  write('peer-export.json', JSON.stringify(mine));
  const committed = load();
  assert.deepEqual(committed.db, update(second, {name:'Host edit'}));
  write('peer.conflict');
  await wait('half.ready');
  assert.equal(call('desk/team', {action:'probe'}).blocked, true, 'Concurrent writer bypassed lock');
  write('lock.observed');
  await wait('writer.stopped');
  assert.deepEqual(load(), committed, 'Restart lost the committed revision');
  assert.deepEqual(read('Trial.planner-team.bak'), second);
  const leftovers = fs.readdirSync(folder).filter(name => /^Trial\.planner-team\.[a-f0-9]{32}\.tmp$/.test(name));
  assert.equal(leftovers.length, 1);
  assert.throws(() => read(leftovers[0]), SyntaxError);
  await save(committed, update(committed, {notes:'Recovered'}));
  write('peer.done');
}

async function runHost() {
  fs.mkdirSync(folder);
  let child, finished;
  try {
    write('trial.v1');
    call('desk/team', {action:'new', db:base});
    const first = load();
    if (local) {
      child = spawn(process.execPath, [__filename, '--local-peer', folder], {stdio:'inherit', windowsHide:true});
      finished = new Promise(resolve => child.once('exit', resolve));
    } else {
      console.log('Start on the second PC within three minutes using its path to this folder');
      console.log('node Build/QA/shared-recovery.cjs --peer "' + folder + '"');
    }
    await wait('peer.ready');
    await save(first, update(first, {notes:'Host'}));
    write('host.first');
    await wait('peer.merged');
    const second = load();
    assert.deepEqual(second.db, update(first, {client:'Peer', notes:'Host'}));
    const latest = await save(second, update(second, {name:'Host edit'}));
    write('host.second');
    await wait('peer.conflict');
    assert.deepEqual(read('peer-export.json'), update(second, {name:'Peer edit'}));
    assert.equal(load().tag, latest.tag);
    call('desk/team', {action:'crash', tag:latest.tag, db:update(latest, {notes:'Partial'})});
    write('writer.stopped');
    await wait('peer.done');
    if (local) assert.equal(await finished, 0, 'Peer did not exit cleanly');
    assert.deepEqual(load().db, update(latest, {notes:'Recovered'}));
    assert.deepEqual(read('Trial.planner-team.bak').db, latest.db);
    console.log(JSON.stringify({mode:local ? 'two local processes' : 'operator-supplied folder',
      plannerMerge:true, conflictExport:true, exclusiveLock:true, interruptedWriter:true,
      recoveredBackup:true, postRestartSave:true, nativeDesktop:false}));
  } finally {
    if (local) {
      if (child && child.exitCode === null && child.signalCode === null) {
        child.kill();
        await finished;
      }
      assert.equal(path.dirname(path.resolve(folder)), path.resolve(os.tmpdir()));
      assert.match(path.basename(folder), /^epp-trial-[a-f0-9]{32}$/);
      fs.rmSync(folder, {recursive:true, force:true, maxRetries:3});
    }
  }
}

(peer ? runPeer() : runHost()).catch(error => {
  console.error(error);
  process.exitCode = 1;
});
