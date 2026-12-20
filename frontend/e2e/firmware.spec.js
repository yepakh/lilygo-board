import { test, expect } from '@playwright/test';
import { spawn } from 'node:child_process';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import readline from 'node:readline';
import { createHash } from 'node:crypto';

let child, directory, base;
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');

test.beforeAll(async () => {
  directory = await mkdtemp(path.join(tmpdir(), 'lilygo-e2e-'));
  const script = `import server,sys\nserver.init_db(sys.argv[1])\ns=server.ThreadingHTTPServer(('127.0.0.1',0),server.Handler)\ns.db_path=sys.argv[1]\nprint(s.server_port,flush=True)\ns.serve_forever()`;
  child = spawn(process.env.PYTHON || 'python', ['-u', '-c', script, path.join(directory, 'test.sqlite3')], { cwd: path.join(root, 'service'), stdio: ['ignore', 'pipe', 'ignore'] });
  const line = readline.createInterface({input: child.stdout});
  const port = await new Promise((resolve, reject) => { line.once('line', resolve); child.once('error', reject); child.once('exit', code => reject(new Error('Test server exited: ' + code))); });
  base = `http://127.0.0.1:${port}`;
});

function baseImage(payload) {
  const header = Buffer.alloc(24);
  header[0] = 0xe9; header[1] = 1; header.writeUInt16LE(9, 12); header[23] = 1;
  const descriptor = Buffer.alloc(4);
  descriptor.writeUInt32LE(0xabcd5432);
  const data = Buffer.concat([descriptor, Buffer.from('LILYGO_BASE_FW_V1' + payload)]);
  const segment = Buffer.alloc(8);
  segment.writeUInt32LE(0x3c000020); segment.writeUInt32LE(data.length, 4);
  let checksum = 0xef;
  for (const byte of data) checksum ^= byte;
  const body = Buffer.concat([header, segment, data]);
  const padded = Buffer.concat([body, Buffer.alloc((15 - body.length % 16 + 16) % 16), Buffer.from([checksum])]);
  return Buffer.concat([padded, createHash('sha256').update(padded).digest()]);
}

test('upload, independently apply, retry and clear base releases', async ({page, request}) => {
  const before = await (await request.get(base + '/api/deployment/status')).json();
  const image = baseImage('new');
  await page.goto(base + '/manage');
  await page.getByLabel('Base firmware version').fill('2.0');
  await page.getByLabel('Base firmware binary').setInputFiles({name:'updater.bin',buffer:image});
  await page.getByRole('button', {name:'Upload base firmware'}).click();
  await expect(page.getByText('Base firmware uploaded.')).toBeVisible();
  expect((await (await request.get(base + '/api/base/status')).json()).selection).toBeNull();
  await page.getByRole('link', {name:/Back to dashboard/}).click();
  await page.getByLabel('Base firmware release').selectOption('2.0');
  await page.getByRole('button', {name:'Apply base firmware'}).click();
  await expect(page.getByText('Selected base release: 2.0')).toBeVisible();
  const first = (await (await request.get(base + '/api/base/status')).json()).selection.id;
  await page.getByRole('button', {name:'Apply base firmware'}).click();
  await expect.poll(async () => (await (await request.get(base + '/api/base/status')).json()).selection.id).toBeGreaterThan(first);
  expect(await (await request.get(base + '/api/deployment/status')).json()).toEqual(before);
  expect(await (await request.get(base + '/api/base/releases/2.0/firmware.bin')).body()).toEqual(image);
  await page.getByRole('button', {name:'Clear selection'}).click();
  await expect(page.getByText('No base release selected.')).toBeVisible();
});

test.afterAll(async () => {
  if (child && child.exitCode === null) { child.kill(); await new Promise(resolve => child.once('exit', resolve)); }
  if (directory) await rm(directory, {recursive:true, force:true});
});

test('add firmware, configure, apply, reload and retrieve the original image', async ({page, request}) => {
  const binary = Buffer.from('synthetic firmware bytes');
  const png = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+/l3sAAAAASUVORK5CYII=', 'base64');
  await page.goto(base + '/manage');
  await page.getByLabel('Name', {exact:true}).fill('Integration dashboard');
  await page.getByLabel('Description').fill('Test display');
  await page.getByLabel('Firmware binary', {exact:true}).setInputFiles({name:'fixture.bin',mimeType:'application/octet-stream',buffer:binary});
  await page.getByLabel('Screen preview').setInputFiles({name:'preview.png',mimeType:'image/png',buffer:png});
  await page.getByLabel('Template format').selectOption('json');
  await page.getByLabel('Configuration template').fill('{\"stop\":\"{{stop}}\"}');
  await page.getByLabel('Default settings (JSON)').fill('{"stop":"1"}');
  await page.getByRole('button',{name:'Save firmware'}).click();
  await expect(page.getByRole('status')).toHaveText('Firmware saved.');
  await page.getByRole('link',{name:/Back to dashboard/}).click();
  await expect(page.getByRole('region', {name:'Active firmware'})).toContainText('No firmware applied.');
  await expect(page.getByLabel('Firmware', {exact:true})).toHaveValue('1');
  await expect(page.getByAltText('Preview of Integration dashboard')).toBeVisible();
  await expect(page.getByLabel('Stop')).toHaveValue('1');
  await page.getByLabel('Stop').fill('A\"1\\x');
  await page.getByRole('button',{name:/Apply firmware/}).click();
  await expect(page.getByRole('status')).toHaveText('Integration dashboard is ready for the board.');
  for (const viewport of [{width:1280, height:800}, {width:375, height:812}]) {
    await page.setViewportSize(viewport);
    const [eyebrow, notice, selection] = await Promise.all([
      page.locator('.eyebrow').boundingBox(),
      page.getByRole('status').boundingBox(),
      page.locator('.selection').boundingBox(),
    ]);
    expect(eyebrow).toBeTruthy();
    expect(notice).toBeTruthy();
    expect(selection).toBeTruthy();
    expect.soft(notice.y - (eyebrow.y + eyebrow.height), `Eyebrow gap at ${viewport.width}px`).toBeGreaterThanOrEqual(8);
    expect.soft(selection.y - (notice.y + notice.height), `Selection gap at ${viewport.width}px`).toBeGreaterThanOrEqual(8);
  }
  await expect(page.getByRole('region', {name:'Active firmware'})).toContainText('Integration dashboard');
  await page.reload();
  await expect(page.getByRole('region', {name:'Active firmware'})).toContainText('Integration dashboard');
  await expect(page.getByLabel('Stop')).toHaveValue('A\"1\\x');
  const deployment = await (await request.get(base + '/api/deployment')).json();
  expect(JSON.parse(deployment.config)).toEqual({stop:'A\"1\\x'});
  const response = await request.get(base + `/api/deployments/${deployment.id}/firmware.bin`);
  expect(await response.body()).toEqual(binary);
  await page.goto(base + '/manage');
  await expect(page.getByRole('option', {name:'Integration dashboard'})).toBeAttached();
  page.once('dialog', dialog => dialog.accept());
  await page.getByRole('button', {name:'Delete', exact:true}).click();
  await expect(page.getByRole('status')).toHaveText('Firmware deleted.');
  expect(await (await request.get(base + `/api/deployments/${deployment.id}/firmware.bin`)).body()).toEqual(binary);
  await page.goto(base + '/');
  await expect(page.getByRole('region', {name:'Active firmware'})).toContainText('Integration dashboard');
});
