import test from 'node:test';
import assert from 'node:assert/strict';
import {capacityInputs, requireCapacityRejection, settingChecks, checkedChoices, inPool, releaseJobs, run} from '../tools/browser_link_reference.mjs';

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
test('hot_code 1 is checked only for a kit that carries a hot-code plan', () => {
  // The cpu extension declares hot_code at 0. A kit exported without a plan (a catalog collection) cannot build 1:
  // the builder refuses it, so the check links only its own 0. With a plan, 1 is checked beside it.
  const kit = {machines: [], extensions: [{id: 'cpu', claims: [], actions: [], linked: false,
    capabilities: ['fast_helpers', 'hot_code'], settings: {fast_helpers: {value: 0}, hot_code: {value: 0}}}],
    unitSources: {fast_helpers: {'1': []}}};
  const values = checks => checks.filter(c => 'hot_code' in c.settings).map(c => c.settings.hot_code);
  assert.deepEqual(values(settingChecks(kit)), []);
  assert.deepEqual(settingChecks(kit), [{extensions: ['cpu'], settings: {fast_helpers: 1}}]);
  assert.deepEqual(values(settingChecks({...kit, hotCode: {regions: []}})), [1]);
  // An extension already at 1 adds no further hot_code check.
  const on = {...kit, hotCode: {regions: []}, extensions: [{...kit.extensions[0], settings: {hot_code: {value: 1}}}]};
  assert.deepEqual(values(settingChecks(on)), []);
});

test('the release check links every extension choice only with the linked selection', () => {
  // replace shares capture's claim, so no choice holds both: the largest choices are observer+capture and observer+replace.
  const kit = {extensions: [{id:'observer', claims:[]}, {id:'capture', claims:['record_double_tap']}, {id:'replace', claims:['record_double_tap']}]};
  const named = ({all, standard, expanded}) => ({standard: standard.map(i => all[i].join('+')), expanded: expanded.map(i => all[i].join('+'))});
  assert.deepEqual(named(checkedChoices(kit)), {standard: ['', 'observer', 'capture', 'observer+capture', 'replace', 'observer+replace'],
    expanded: ['', 'observer+capture', 'observer+replace']});
  const every = checkedChoices(kit, true);
  assert.deepEqual(every.standard, [...every.all.keys()]);
  assert.deepEqual(every.expanded, [...every.all.keys()]);
  // Without conflicts each extension adds one standard link per selection, not twice as many.
  const many = {extensions: Array.from({length: 9}, (_, i) => ({id: 'e' + i, claims: []}))};
  assert.deepEqual([checkedChoices(many).standard.length, checkedChoices(many).expanded.length], [11, 2]);
  assert.equal(checkedChoices(many, true).standard.length, 512);
  // Every 4 MiB choice is also linked at standard memory, and no extensions is always checked.
  for (const k of [kit, many, {}]) {
    const {all, standard, expanded} = checkedChoices(k);
    assert.ok(expanded.every(i => standard.includes(i)));
    assert.deepEqual(all[standard[0]], []);
  }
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
});
