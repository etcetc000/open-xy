import test from 'node:test';
import assert from 'node:assert/strict';
import {capacityInputs, requireCapacityRejection, settingChecks, extensionChecks, inPool, releaseJobs, run} from '../tools/browser_link_reference.mjs';

function rejection(excess=12) {
  return {status:1, signal:null, stdout:Buffer.alloc(0), stderr:Buffer.from(
    "ld: result.elf section `.bss' will not fit in region `MODULE'\n" +
    'ld: Module overlaps the relocated tables\n' +
    "ld: region `MODULE' overflowed by " + excess + ' bytes\n')};
}
test('capacity qualification requires the GNU boundary error and exact overflow size', () => {
  requireCapacityRejection(rejection(), 12);
  assert.throws(() => requireCapacityRejection(rejection(13), 12), /disagree/);
  for (const change of [{status:0}, {status:null}, {signal:'SIGTERM'}, {stdout:Buffer.from('unexpected')},
    {stderr:Buffer.from('ld: undefined reference to missing')}, {stderr:Buffer.from('')},
    {stderr:Buffer.from("ld: region `MODULE' overflowed by 12 bytes")},
    {stderr:Buffer.concat([rejection().stderr, Buffer.from('ld: undefined reference to missing')])}]) {
    assert.throws(() => requireCapacityRejection({...rejection(), ...change}, 12));
  }
});
test('capacity reference rebases module fallbacks without moving stock addresses or changing inputs', () => {
  const expanded = {module_base:0x1000, reserved_bytes:0x400, table_bytes:0};
  const standard = {module_base:0x1200, reserved_bytes:0x200, table_bytes:0};
  const linked = {sizes:{allocated:0x240}, aliases:new Map([['absent',0x1010],['stock',0x5000]])};
  const inputs = capacityInputs(linked, expanded, standard);
  assert.deepEqual([...inputs.aliases], [['absent',0x1210],['stock',0x5000]]);
  assert.equal(linked.aliases.get('absent'), 0x1010);
  assert.throws(() => capacityInputs({...linked,sizes:{allocated:0x200}}, expanded, standard), /exceed standard/);
});
test('the capabilities a selected extension turns on are checked off only for recovery', () => {
  // The cpu extension has no settings: selected, its fast_helpers and hot_code are on in every build. Recovery of an
  // OS made when they had settings links them off beside it, so the check links fast_helpers 0 and, only for a kit
  // that carries a hot-code plan (without one no choice runs the step), hot_code 0.
  const kit = {machines: [], extensions: [{id: 'cpu', claims: [], actions: [], linked: false,
    capabilities: ['fast_helpers', 'hot_code']}], unitSources: {fast_helpers: {'0': [], '1': []}}};
  const values = checks => checks.filter(c => 'hot_code' in c.settings).map(c => c.settings.hot_code);
  assert.deepEqual(values(settingChecks(kit)), []);
  assert.deepEqual(settingChecks(kit), [{extensions: ['cpu'], settings: {fast_helpers: 0}}]);
  assert.deepEqual(values(settingChecks({...kit, hotCode: {regions: []}})), [0]);
  // An extension without hot_code adds no hot_code check.
  const without = {...kit, hotCode: {regions: []}, extensions: [{...kit.extensions[0], capabilities: ['fast_helpers']}]};
  assert.deepEqual(values(settingChecks(without)), []);
});

test('the default release checks each extension on the native set and full combinations on individual machines', () => {
  const extensions = Array.from({length: 9}, (_, i) => ({id: 'e' + i, claims: []}));
  const kit = {extensions};
  const {linked, individual, sample} = extensionChecks(kit);
  const ids = extensions.map(e => e.id);
  const common = [[], ...ids.map(id => [id]), ids];
  for (const native of [false, true])
    assert.deepEqual(linked.filter(c => Boolean(c.native) === native).map(c => c.extensions), common);
  assert.deepEqual(individual.map(c => c.extensions), [[], ids]);
  assert.deepEqual(sample, individual);
  const wide = extensionChecks(kit, true);
  assert.equal(wide.linked.length, 2 * 512);
  assert.deepEqual(wide.individual.map(c => c.extensions), common);
  assert.deepEqual(linked, wide.linked.filter(c => c.extensions.length <= 1 || c.extensions.length === 9));
  assert.deepEqual(extensionChecks({}).individual, [{name: '0', extensions: []}]);
});

test('conflicts preserve every maximal set, including a maximal singleton', () => {
  const extensions = [{id: 'one', claims: ['a']}, {id: 'two', claims: ['b']},
    {id: 'both', claims: ['a', 'b']}];
  const checks = extensionChecks({extensions});
  assert.deepEqual(checks.individual.map(c => c.extensions), [[], ['one', 'two'], ['both']]);
  assert.deepEqual(checks.linked.filter(c => c.native).map(c => c.extensions),
    [[], ['one'], ['two'], ['one', 'two'], ['both']]);
});

test('sample engines exercise Sample Studio alone and the native set checks recovery settings', () => {
  const kit = {extensions: [{id: 'studio', claims: [], sample_studio: {}},
    {id: 'cpu', claims: [], capabilities: ['hot_code']}], hotCode: {}};
  const {linked, individual, sample} = extensionChecks(kit);
  assert.deepEqual(individual.map(c => c.extensions), [[], ['studio', 'cpu']]);
  assert.deepEqual(sample.map(c => c.extensions), [[], ['studio', 'cpu'], ['studio']]);
  const recovery = linked.filter(c => c.settings);
  assert.deepEqual(recovery.map(c => c.extensions), [['cpu'], ['studio', 'cpu']]);
  assert.ok(recovery.every(c => c.settings.hot_code === 0 && !c.native));
  assert.deepEqual(extensionChecks(kit, true).individual.filter(c => c.settings), recovery);
  const single = extensionChecks({extensions: [kit.extensions[0]]});
  assert.deepEqual(single.sample.map(c => c.extensions), [[], ['studio']]);
});

test('the release check runs its links side by side, in order, and stops at the first failure', async () => {
  let running = 0, most = 0;
  const task = (value, fail) => async () => {
    most = Math.max(most, ++running);
    await new Promise(resolve => setTimeout(resolve, 5));
    running--;
    if (fail) throw new Error('link ' + value);
    return value;
  };
  assert.deepEqual(await inPool([3, 1, 2, 5, 4].map(v => task(v)), 2), [3, 1, 2, 5, 4]);
  assert.equal(most, 2);
  assert.deepEqual(await inPool([], 4), []);
  const started = [];
  const tasks = Array.from({length: 20}, (_, i) => async () => { started.push(i); return task(i, i === 1)(); });
  await assert.rejects(inPool(tasks, 2), /link 1/);
  assert.ok(started.length < 20, 'kept starting links after a failure');
  assert.equal(releaseJobs({OPXY_RELEASE_JOBS: '3'}), 3);
  assert.ok(releaseJobs({}) >= 1);
  assert.equal(releaseJobs({}, 1), 1);
  assert.equal(releaseJobs({OPXY_RELEASE_JOBS: '12'}, 1), 12);
  for (const jobs of ['0', 'two', '-1']) assert.throws(() => releaseJobs({OPXY_RELEASE_JOBS: jobs}), /OPXY_RELEASE_JOBS/);
});

test('a failed tool reports its status and output as requireCapacityRejection reads them', async () => {
  await run(process.execPath, ['-e', '']);
  const error = await run(process.execPath, ['-e', 'process.stderr.write("ld: no"); process.exit(1)']).then(() => null, e => e);
  assert.equal(error.status, 1);
  assert.equal(error.signal, null);
  assert.equal(error.stdout.length, 0);
  assert.equal(error.stderr.toString(), 'ld: no');
  // A tool that could not run carries no status, so it is never taken for a capacity rejection.
  const missing = await run('/nonexistent/ld', []).then(() => null, e => e);
  assert.equal(missing.code, 'ENOENT');
  assert.ok(!('status' in missing));
});
