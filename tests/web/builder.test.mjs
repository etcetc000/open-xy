import test from 'node:test';
import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import {createServer, build} from 'vite';
import {mkdir, mkdtemp, readdir, readFile, realpath, rm, symlink, writeFile} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {outsideCheckout} from '../../vite.config.mjs';

// CI never consumes a developer's local collection or private inputs.
process.env.OPEN_XY_KIT = '';
process.env.OPEN_XY_OUT_DIR = '';
process.env.OPEN_XY_SHOWCASE = '';
const configFile = fileURLToPath(new URL('../../vite.config.mjs', import.meta.url));
async function builtCollection(directory) {
  const bytes = await readFile(join(directory,'kit.json.gz'));
  assert.ok(bytes.length < 25 * 1024 * 1024, 'catalog asset fits Cloudflare');
  return new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'))).json();
}
test('dev server serves browser sources and rejects private paths and writes', async () => {
  const server = await createServer({configFile,mode:'test',logLevel:'silent',server:{port:0}});
  try {
    await server.listen();
    const url = `http://127.0.0.1:${server.httpServer.address().port}`;
    const page = await fetch(url);
    assert.equal(page.status,200);
    const html = await page.text();
    assert.match(html,/@vite\/client/);
    assert.match(html,/src="\/landing.mjs"/);
    // The landing remains styled if its preview module graph cannot load.
    assert.match(html,/<link rel="stylesheet" href="\/landing.css">/);
    assert.match(html,/href="\.\/install.html"/);
    assert.match(html,/href="\.\/machines.html"/);
    const catalog = await (await fetch(url+'/machines.html')).text();
    assert.match(catalog,/src="\/machines.mjs"/);
    assert.match(catalog,/all community machines/);
    const installer = await (await fetch(url+'/install.html')).text();
    assert.match(installer,/src="\/entry.mjs"/);
    assert.match(installer,/id="risk-gate"/);
    assert.deepEqual(await (await fetch(url+'/showcase.json')).json(),{machines:[]});
    for (const path of ['/landing.mjs','/landing.css','/InterDisplay-Thin.woff2','/showcase.mjs','/machine-player.mjs','/device.mjs','/machines.mjs','/cards.mjs','/browse-address.mjs','/browse-controls.mjs','/preview-dialog.mjs','/entry.mjs','/style.css','/app.mjs','/graphics-configuration.mjs','/machine-snapshots.mjs','/graphics-dialog.mjs','/browser.mjs','/wizard.mjs','/ferret.mjs','/xy-forever.mjs','/connect.mjs','/xy-install.mjs','/mtp.mjs','/visuals.mjs','/audition.mjs','/site-bundle.mjs','/hot_code.mjs']) {
      const response = await fetch(url+path); assert.equal(response.status,200,path);
    }
    // Vite's client and the shared renderers load through /@fs/ on every platform.
    const clientEnv = fileURLToPath(new URL('../../node_modules/vite/dist/client/env.mjs', import.meta.url));
    const shared = [...['display.mjs','controls.mjs','graphics.mjs'].map(name =>
      fileURLToPath(new URL('../../sdk/browser/' + name, import.meta.url))),
      // core.mjs imports the init preset template it shares with the tooling.
      fileURLToPath(new URL('../../tooling/default_preset.json', import.meta.url)),
      // The machine player shares the workbench's knobs.
      fileURLToPath(new URL('../../harness/knobs.mjs', import.meta.url))];
    const fsPath = file => '/@fs/' + file.replaceAll('\\', '/').replace(/^\//, '');
    for (const file of [clientEnv, ...shared]) {
      assert.equal((await fetch(url + fsPath(file))).status, 200, fsPath(file));
      // As the browser asks for a JSON module.
      if (file.endsWith('.json')) assert.equal((await fetch(url + fsPath(file) + '?import')).status, 200);
    }
    // Only that file of the tooling.
    const tooling = fsPath(fileURLToPath(new URL('../../tooling/catalog.py', import.meta.url)));
    assert.equal((await fetch(url + tooling)).status, 404, tooling);
    for (const path of ['/kit.json','/.env.local','/local/inputs/os.ldr','/builder/../local/inputs/os.ldr',
      '/%2e%2e/local/inputs/os.ldr','/@fs/C:/Windows/win.ini','/@fs/etc/passwd','/@fs//etc/passwd','/vite.config.mjs','/__open-in-editor?file=README.md']) {
      const response = await fetch(url+path); assert.equal(response.status,404,path);
    }
    assert.equal((await fetch(url+'/style.css',{method:'POST',body:'x'})).status,405);
  } finally { await server.close(); }
});
test('public UI build works without a collection; release build requires one', async () => {
  const directory = await mkdtemp(join(tmpdir(),'open-xy-web-'));
  try {
    await build({configFile,mode:'test',logLevel:'silent',build:{outDir:directory}});
    const html = await readFile(join(directory,'index.html'),'utf8');
    assert.doesNotMatch(html,/@vite\/client|ws:\/\//);
    assert.match(html,/assets\//);
    assert.match(html,/custom firmware/);
    assert.match(await readFile(join(directory,'machines.html'),'utf8'),/all community machines/);
    const installer = await readFile(join(directory,'install.html'),'utf8');
    assert.match(installer,/id="risk-gate"/);
    const client = (await readdir(join(directory,'assets'))).filter(name => /^xy-forever-.*\.js$/.test(name));
    assert.equal(client.length,1);  // its own file: loaded when Connect opens, with its licence
    assert.match(await readFile(join(directory,'assets',client[0]),'utf8'),/^\/\*!\nMIT License\n\nCopyright \(c\) 2026 XY Forever/);
    assert.deepEqual(JSON.parse(await readFile(join(directory,'showcase.json'),'utf8')),{machines:[]});
    const headers = await readFile(join(directory,'_headers'),'utf8');
    assert.match(headers,/Permissions-Policy: midi=\(self\), usb=\(self\), serial=\(self\)$/m);
    const allow = '  Access-Control-Allow-Origin: https://xy-forever.trappar.com';
    assert.ok(headers.includes(`\n/kit.json.gz\n  Cache-Control: no-cache\n${allow}\n/sdk/*\n${allow}\n/assets/*\n`));
    assert.equal(headers.match(/Access-Control-Allow-Origin:/gi)?.length,2);
    await assert.rejects(readFile(join(directory,'kit.json')),/ENOENT/);
    await assert.rejects(readFile(join(directory,'kit.json.gz')),/ENOENT/);
    await assert.rejects(build({configFile,mode:'release',logLevel:'silent',build:{outDir:directory}}),/OPEN_XY_KIT/);
  } finally { await rm(directory,{recursive:true,force:true}); }
});

test('collection builds require fresh external output, including config overrides', async () => {
  const directory = await mkdtemp(join(tmpdir(),'open-xy-release-'));
  const profileSource = await readFile(new URL('../../profiles/opxy-1.2.1.json',import.meta.url));
  // Public profile plus authored metadata; no firmware, stock catalog or tools.
  const screenTemplate = await readFile(new URL('../../sdk/platform/opxy-1.2.1/display/screen.svg',import.meta.url),'utf8');
  const collection = {format:'opxy-browser-kit/1',version:'0.0.2',profile:JSON.parse(profileSource),
    profileSource:profileSource.toString('base64'),objects:[],stockCatalog:'',screenTemplate,
    fixed:{fixture:{engine:34,page:82}}, linked:['fixture'],
    machines:[{id:'fixture',name:'Fixture',kind:'synth',artwork:'<g/>',identity:{engine:34,page:82},origin:'personal',
      description:'catalog text '.repeat(2300000)}]};
  assert.ok(JSON.stringify(collection).length > 25 * 1024 * 1024, 'exercise an oversized collection');
  const source = join(directory,'kit.json');
  const external = join(directory,'site');
  try {
    await writeFile(source,JSON.stringify(collection));
    process.env.OPEN_XY_KIT = fileURLToPath(new URL('../../local/rejected-kit.json',import.meta.url));
    await assert.rejects(createServer({configFile,mode:'test',logLevel:'silent'}),/Machine collection must be outside/);
    process.env.OPEN_XY_KIT = source;
    await assert.rejects(build({configFile,mode:'release',logLevel:'silent'}),/outside every Git checkout/);
    process.env.OPEN_XY_OUT_DIR = external;
    const inside = fileURLToPath(new URL('../../dist/rejected-release',import.meta.url));
    await assert.rejects(build({configFile,mode:'release',logLevel:'silent',build:{outDir:inside}}),/outside every Git checkout/);
    await assert.rejects(readFile(join(inside,'kit.json')),/ENOENT/);
    await assert.rejects(build({configFile,mode:'release',logLevel:'silent',build:{emptyOutDir:true}}),/must not empty/);
    await build({configFile,mode:'release',logLevel:'silent'});
    assert.deepEqual(await builtCollection(external),collection);
    assert.match(await readFile(join(external,'docs/api/index.html'),'utf8'), /Open-XY SDK/);
    await assert.rejects(readFile(join(external,'docs/api/warnings.log')),/ENOENT/);
    // The builder modules, unbundled and unchanged, at the kit's version.
    for (const file of ['builder/core.mjs','builder/hot_code.mjs','sdk/browser/graphics.mjs','tooling/default_preset.json']) {
      assert.deepEqual(await readFile(join(external,'sdk/0.0.2',file)),await readFile(new URL('../../' + file,import.meta.url)),file);
    }
    await assert.rejects(readFile(join(external,'kit.json')),/ENOENT/);
    const showcase = JSON.parse(await readFile(join(external,'showcase.json'),'utf8'));
    assert.equal(showcase.machines[0].id,'fixture');
    assert.equal(showcase.machines[0].artwork,true);
    const screen = JSON.parse(await readFile(join(external,'showcase/fixture.json'),'utf8'));
    assert.equal(screen.artwork,'<g/>');
    assert.equal(screen.identity,undefined);
    await assert.rejects(build({configFile,mode:'release',logLevel:'silent'}),/fresh, empty output/);
    assert.deepEqual(await builtCollection(external),collection);
    // Development remains possible without configuring a build destination.
    process.env.OPEN_XY_OUT_DIR = '';
    const server = await createServer({configFile,mode:'test',logLevel:'silent',server:{port:0}});
    try {
      await server.listen();
      const response = await fetch(`http://127.0.0.1:${server.httpServer.address().port}/kit.json`);
      assert.deepEqual(await response.json(),collection);
      const base = `http://127.0.0.1:${server.httpServer.address().port}`;
      assert.deepEqual(await (await fetch(base+'/showcase/fixture.json')).json(),screen);
      assert.equal((await fetch(base+'/showcase/unknown.json')).status,404);
    } finally { await server.close(); }
    const deployOutput = join(directory,'deploy-site');
    const deploy = spawnSync(process.execPath,
      ['tools/deploy_cloudflare.mjs','--dry-run','--outdir',join(directory,'wrangler')], {
        cwd:fileURLToPath(new URL('../../',import.meta.url)), encoding:'utf8',
        windowsHide:true, timeout:120000,
        env:{...process.env, OPEN_XY_KIT:source, OPEN_XY_OUT_DIR:deployOutput,
          WRANGLER_SEND_METRICS:'false'},
      });
    assert.equal(deploy.status,0,deploy.stdout + deploy.stderr);
    assert.match(deploy.stdout,/dry.run/i);
    assert.deepEqual(await builtCollection(deployOutput),collection);
  } finally {
    process.env.OPEN_XY_KIT = '';
    process.env.OPEN_XY_OUT_DIR = '';
    await rm(directory,{recursive:true,force:true});
  }
});

test('storage boundary recognizes other checkouts, worktrees and junctions', async () => {
  // outsideCheckout returns physical paths, and macOS's temporary folder is behind a symlink.
  const directory = await realpath(await mkdtemp(join(tmpdir(),'open-xy-boundary-')));
  try {
    for (const kind of ['checkout','worktree']) {
      const checkout = join(directory,kind);
      await mkdir(checkout);
      if (kind === 'checkout') await mkdir(join(checkout,'.git'));
      else await writeFile(join(checkout,'.git'),'gitdir: ../checkout/.git/worktrees/test');
      assert.throws(()=>outsideCheckout(join(checkout,'ignored','new','site'),'Output'),/outside every Git checkout/);
      const redirect = join(directory,`${kind}-link`);
      await symlink(checkout,redirect,'junction');
      assert.throws(()=>outsideCheckout(join(redirect,'new','site'),'Output'),/outside every Git checkout/);
    }
    const external = join(directory,'external','new');
    assert.equal(outsideCheckout(external,'Output'),external);
  } finally { await rm(directory,{recursive:true,force:true}); }
});
