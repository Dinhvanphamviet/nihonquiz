const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path'), os = require('node:os'), ts = require('typescript');
const { app, BrowserWindow, ipcMain } = require('electron');
const { pathToFileURL } = require('node:url');
const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-exam-recovery-'));
app.setPath('userData', directory);
function load(file) {
  const filename = path.resolve(__dirname, '../src/renderer', file + '.ts'), module = { exports: {} };
  const source = ts.transpileModule(fs.readFileSync(filename, 'utf8'), { compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 } }).outputText;
  new Function('require', 'module', 'exports', source)(name => name.startsWith('.') ? load(path.resolve(path.dirname(filename), name)) : require(name), module, module.exports);
  return module.exports;
}
let window;
async function main() {
  const preview = load('features/exam/model/previewAdapter').createPreviewAdapter(7);
  const catalog = await preview.getRoomCreationCatalog();
  const config = { exam_format: 'custom', selection_mode: 'total', jlpt_level: 'N5', topic_id: null, duration_seconds: 1800, difficulty_quotas: { 1: 4, 2: 0, 3: 0, 4: 0, 5: 0 } };
  const { id, session } = await preview.startPractice(config);
  const page = await preview.getExamSection(id, 1);
  const audioRoot = path.resolve(__dirname, '../src/renderer/public/exam-preview');
  const audio = fs.readFileSync(path.join(audioRoot, fs.readdirSync(audioRoot).find(file => file.endsWith('.wav'))));
  session.exam.exam_id = 123;
  const groups = Array.from({ length: 4 }, (_, index) => {
    const position = index + 1, asset = 'test-audio-' + position;
    const question = structuredClone(page.groups[0].questions[0]);
    question.position = position;
    question.prompt.blocks.push({ type: 'audio', asset_version_id: asset });
    return { ...structuredClone(page.groups[0]), group_position: position, questions: [question],
      instructions: { blocks: [
        { type: 'text', text: 'NihonQuiz mock v1 · Nghe hiểu · N5 · Nghe nhiệm vụ · Mức 1 · Mẫu 019' },
        { type: 'text', text: '音声を聞いて、答えを一つ選んでください。' },
      ] },
      assets: [{ id: asset, kind: 'audio', media_type: 'audio/wav', byte_size: audio.length, sha256: 'a'.repeat(64) }] };
  });
  ipcMain.on('exam-recovery-fixture', event => { event.returnValue = { session, groups, topics: catalog.topics, audio: [...audio] }; });
  await app.whenReady();
  window = new BrowserWindow({ show: false, width: 1440, height: 1000, webPreferences: {
    contextIsolation: true, sandbox: true, nodeIntegration: false, backgroundThrottling: false,
    preload: path.join(__dirname, 'exam-recovery.preload.cjs'),
  } });
  const errors = [];
  window.webContents.on('console-message', event => { if (event.level === 'error') errors.push(event.message); });
  const js = code => window.webContents.executeJavaScript(code);
  async function wait(expression) {
    const until = Date.now() + 15000;
    while (Date.now() < until) { if (await js(expression)) return; await new Promise(resolve => setTimeout(resolve, 30)); }
    throw new Error('Timed out: ' + expression + '\n' + await js('document.body.innerText'));
  }
  async function button(label) {
    await js(`(()=>{const b=[...document.querySelectorAll('button')].find(b=>b.textContent.trim()===${JSON.stringify(label)});if(!b||b.disabled)throw new Error('Button unavailable: '+${JSON.stringify(label)});b.click()})()`);
  }
  await window.loadURL(pathToFileURL(path.resolve(__dirname, '../out/renderer/index.html')).href + '#/app/practice');
  await wait(`!!document.querySelector('[aria-label="Cài đặt"]')`);
  await js(`document.querySelector('[aria-label="Cài đặt"]').click()`);
  await wait(`!!document.getElementById('connection-host') && !document.getElementById('connection-host').disabled`);
  // Opening settings on an existing connection must keep the form open.
  assert.equal(await js(`!!document.querySelector('[role="dialog"]')`), true);
  await js(`(()=>{const field=document.getElementById('connection-host');Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value').set.call(field,'fail.test');field.dispatchEvent(new Event('input',{bubbles:true}));})()`);
  await button('Lưu và kết nối');
  await wait(`document.body.innerText.includes('Không thể kết nối máy chủ thử.')`);
  assert.equal(await js(`!!document.querySelector('[role="dialog"]')`), true);
  await js(`(()=>{const field=document.getElementById('connection-host');Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value').set.call(field,'localhost');field.dispatchEvent(new Event('input',{bubbles:true}));})()`);
  await button('Lưu và kết nối');
  await wait(`!document.querySelector('[role="dialog"]')`);
  await wait(`!!document.querySelector('button[type="submit"]:not(:disabled)')`);
  await button('Bắt đầu luyện tập');
  await wait(`document.body.innerText.includes('Kiểm tra bài đã tạo')`);
  assert.equal(await js(`document.querySelector('button[type="submit"]').disabled`), true);
  assert.equal(await js(`__examRecoveryTest.starts()`), 1);
  await button('Kiểm tra bài đã tạo');
  await wait(`!!document.querySelector('a[href$="/app/practice/123/exam"]')`);
  assert.equal(await js(`__examRecoveryTest.starts()`), 1, 'recovery must not create another practice');
  await js(`__examRecoveryTest.failNextStatus();document.querySelector('a[href$="/app/practice/123/exam"]').click()`);
  await wait(`document.body.innerText.includes('Đang kết nối lại.')`);
  await button('Thử lại');
  await wait(`!!document.querySelector('[data-slot="exam-question"]') && __examRecoveryTest.downloads().length===1`);
  assert.equal(await js(`document.body.innerText.includes('NihonQuiz mock v1')`), false);
  assert.equal(await js(`document.body.innerText.includes('音声を聞いて、答えを一つ選んでください。')`), true);
  await button('Câu tiếp');
  await wait(`!!document.getElementById('answer-2-1') && __examRecoveryTest.downloads().length===2`);
  await button('Câu tiếp'); await wait(`!!document.getElementById('answer-3-1')`);
  await button('Câu tiếp'); await wait(`!!document.getElementById('answer-4-1')`);
  assert.deepEqual(await js(`__examRecoveryTest.downloads()`), ['test-audio-1', 'test-audio-2']);
  await js(`__examRecoveryTest.release(0)`);
  await wait(`__examRecoveryTest.downloads().length===3`);
  assert.deepEqual(await js(`__examRecoveryTest.downloads()`), ['test-audio-1', 'test-audio-2', 'test-audio-4']);
  await js(`__examRecoveryTest.release(1);__examRecoveryTest.release(2)`);
  await wait(`document.querySelector('audio')?.readyState>=1`);
  assert.equal(await js(`(async()=>{const audio=document.querySelector('audio');audio.muted=true;await audio.play();audio.pause();return audio.duration>0})()`), true);
  assert.equal(await js(`document.body.innerText.includes('Một số tệp ảnh hoặc âm thanh chưa tải được.')`), false);
  await js(`__examRecoveryTest.review(); location.hash='/app/practice/123/review'`);
  await wait(`!!document.querySelector('[data-slot="practice-review-question"]')`);
  for (const [width, height] of [[1920, 1080], [1024, 768], [900, 650]]) {
    window.setContentSize(width, height);
    await js('new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)))');
    const layout = await js(`(()=>{
      const card=document.querySelector('[data-slot="practice-review-question"]'), main=card.closest('main');
      const box=card.getBoundingClientRect(), area=main.getBoundingClientRect();
      return {bottom:box.bottom, minimum:area.bottom-parseFloat(getComputedStyle(main).paddingBottom),
        fits:document.documentElement.scrollWidth<=innerWidth && card.scrollWidth<=card.clientWidth};
    })()`);
    assert.ok(layout.bottom >= layout.minimum - 2, 'review card fills remaining height at '+width+'x'+height);
    assert.equal(layout.fits, true, 'review has no horizontal overflow at '+width+'x'+height);
  }
  assert.deepEqual(errors, []);
  console.log('Exam recovery Electron: uncertain create blocked/reconciled without replay; failed initial IPC retried; rapid media navigation skips obsolete groups and WAV plays OK');
}
main().then(() => { window?.destroy(); app.quit(); }).catch(error => { console.error(error); window?.destroy(); app.exit(1); });
