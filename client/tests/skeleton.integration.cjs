const assert = require('node:assert/strict');
const fs = require('node:fs'), os = require('node:os'), path = require('node:path');
const { pathToFileURL } = require('node:url');
const { app, BrowserWindow } = require('electron');
app.setPath('userData', fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-skeleton-')));
let window;
async function run() {
  await app.whenReady();
  window = new BrowserWindow({ show: false, width: 1440, height: 1000, webPreferences: {
    sandbox: true, contextIsolation: true, nodeIntegration: false, backgroundThrottling: false,
    preload: path.join(__dirname, 'exam-ui.preload.cjs'),
  } });
  const errors = [], held = new Map();
  window.webContents.on('console-message', event => { if (event.level === 'error') errors.push(event.message); });
  window.webContents.session.webRequest.onBeforeRequest({ urls: ['file://*/*'] }, (details, callback) => {
    const match = details.url.match(/\/(practicePage|examPage|examResultPage)-[^/]+\.js$/);
    if (match) held.set(match[1], () => callback({ cancel: false }));
    else callback({ cancel: false });
  });
  const js = code => window.webContents.executeJavaScript(code);
  async function wait(check, label) {
    const deadline = Date.now() + 18000;
    while (Date.now() < deadline) {
      if (typeof check === 'string' ? await js(check) : await check()) return;
      await new Promise(resolve => setTimeout(resolve, 20));
    }
    throw new Error('Timeout: ' + label + '\n' + await js('document.body.innerText'));
  }
  async function button(label) {
    await js(`(()=>{const node=[...document.querySelectorAll('button')].find(node=>node.textContent.trim()===${JSON.stringify(label)});if(!node||node.disabled)throw new Error('Missing button: '+${JSON.stringify(label)});node.click()})()`);
  }
  async function skeleton(layout) {
    await wait(`!!document.querySelector('[data-slot="page-skeleton"][data-layout="${layout}"] [data-slot="skeleton"]')`, layout);
    assert.equal(await js(`!!document.querySelector('[data-slot="app-layout"]')`), layout !== 'exam');
    for (const [width, height] of [[1440,1000], [1024,768]]) {
      window.setContentSize(width, height);
      await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve(true))))');
      assert.equal(await js('document.documentElement.scrollWidth <= innerWidth'), true, layout + ' fits ' + width);
    }
  }
  await window.loadURL(pathToFileURL(path.resolve(__dirname, '../out/renderer/index.html')).href + '#/app/practice');
  await wait(() => held.has('practicePage'), 'practice chunk requested');
  await skeleton('form');
  fs.writeFileSync(path.resolve(__dirname, '../out/skeleton-practice.png'), (await window.capturePage()).toPNG());
  held.get('practicePage')();
  await wait(`!!document.querySelector('[data-slot="exam-configuration"] button[type="submit"]:not(:disabled)')`, 'practice ready');
  assert.equal(await js(`!!document.querySelector('[data-slot="page-skeleton"]')`), false);
  await button('Bắt đầu luyện tập');
  await wait(() => held.has('examPage'), 'exam chunk requested');
  await skeleton('exam');
  fs.writeFileSync(path.resolve(__dirname, '../out/skeleton-exam.png'), (await window.capturePage()).toPNG());
  held.get('examPage')();
  await wait(`!!document.getElementById('answer-1-1')`, 'first question');
  await button('Câu tiếp');
  await wait(`!!document.getElementById('answer-2-1')`, 'next question');
  assert.equal(await js(`!!document.querySelector('[data-slot="page-skeleton"]')`), false, 'cached question does not load the whole page again');
  await button('Nộp bài'); await button('Xác nhận nộp bài');
  await wait(() => held.has('examResultPage'), 'result chunk requested');
  await skeleton('result');
  held.get('examResultPage')();
  await wait(`!!document.querySelector('[data-slot="exam-result"]')`, 'result ready');
  assert.equal(await js(`!!document.querySelector('[data-slot="page-skeleton"]')`), false);
  assert.deepEqual(errors, []);
  console.log('Skeleton Electron: deferred practice/exam/result modules show matching placeholders; release renders data immediately; cached question navigation has no page skeleton; 1024px/1440px fit OK');
}
run().then(() => { window?.destroy(); app.quit(); }).catch(error => { console.error(error); window?.destroy(); app.exit(1); });
