const assert = require('node:assert/strict')
const path = require('node:path'), os = require('node:os'), fs = require('node:fs')
const { pathToFileURL } = require('node:url')
const { app, BrowserWindow } = require('electron')
const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-render-recovery-'))
app.setPath('userData', directory)
let window
async function run() {
  await app.whenReady()
  window = new BrowserWindow({ show: false, webPreferences: {
    sandbox: true, contextIsolation: true, nodeIntegration: false,
    preload: path.join(__dirname, 'exam-ui.preload.cjs'),
  } })
  let blocked = 0
  window.webContents.session.webRequest.onBeforeRequest({ urls: ['file://*/*'] }, (details, callback) => {
    const cancel = /\/examPage-[^/]+\.js$/.test(details.url)
    if (cancel) blocked++
    callback({ cancel })
  })
  const js = code => window.webContents.executeJavaScript(code)
  async function wait(expression) {
    const deadline = Date.now() + 18000
    while (Date.now() < deadline) {
      if (await js(expression)) return
      await new Promise(resolve => setTimeout(resolve, 30))
    }
    throw new Error('Timeout: ' + expression + '\n' + await js('document.body.innerText'))
  }
  await window.loadURL(pathToFileURL(path.resolve(__dirname, '../out/renderer/index.html')).href + '#/app/practice/preview-practice/exam')
  await wait(`document.body.innerText.includes('Tải lại giao diện')`)
  assert.ok(blocked > 0, 'simulate an unavailable exam chunk after a build')
  assert.equal(await js(`document.querySelector('[role="alert"] h1').textContent`), 'Chưa thể hiển thị màn hình')
  window.webContents.session.webRequest.onBeforeRequest(null)
  await js(`document.querySelector('[role="alert"] button').click()`)
  await wait(`!!document.querySelector('[data-slot="exam-question"]')`)
  assert.equal(await js(`location.hash`), '#/app/practice/preview-practice/exam')
  assert.equal(await js(`document.body.innerText.includes('Tải lại giao diện')`), false)
  console.log('Renderer recovery: failed lazy exam chunk shows recovery screen; reload restores the same practice route OK')
}
run().then(() => { window?.destroy(); app.quit() }).catch(error => { console.error(error); app.exit(1) })
