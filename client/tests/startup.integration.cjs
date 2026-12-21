const assert = require('node:assert/strict')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const tls = require('node:tls')
const { app, BrowserWindow } = require('electron')

const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-startup-'))
const saved = process.argv.includes('--saved')
const endpoint = { host: '192.168.1.20', port: 9443 }
app.setPath('userData', directory)
fs.writeFileSync(path.join(directory, 'ca.pem'), tls.rootCertificates[0])
if (saved) fs.writeFileSync(path.join(directory, 'connection-settings.json'), JSON.stringify(endpoint))
process.env.NIHONQUIZ_HOST = '127.0.0.1'
process.env.NIHONQUIZ_PORT = '8443'
process.env.NIHONQUIZ_SERVER_NAME = 'localhost'
process.env.NIHONQUIZ_CA_PATH = path.join(directory, 'ca.pem')
let connectionAttempts = 0
tls.connect = () => { ++connectionAttempts; throw Object.assign(new Error('Unexpected automatic connection'), { code: 'ECONNREFUSED' }) }
BrowserWindow.prototype.show = function () {}

// Run the production Main entry point; only keep its window hidden and count TLS attempts.
require('../out/main/index.js')

async function waitFor(check, label) {
  const deadline = Date.now() + 15000
  while (Date.now() < deadline) {
    if (await check()) return
    await new Promise(resolve => setTimeout(resolve, 25))
  }
  throw new Error(`Timed out: ${label}`)
}
async function run() {
  await waitFor(() => BrowserWindow.getAllWindows().length === 1, 'production window')
  const window = BrowserWindow.getAllWindows()[0]
  const js = expression => window.webContents.executeJavaScript(expression)
  await waitFor(() => js(`!!document.querySelector('[aria-label="Mở Cài đặt"]')`).catch(() => false), 'welcome header')
  await new Promise(resolve => setTimeout(resolve, 150))
  assert.equal(connectionAttempts, 0)
  assert.equal((await js('window.desktop.getConnectionStatus()')).state, 'disconnected')
  assert.equal((await js('window.desktop.getAuthState()')).status, 'unauthenticated')
  assert.equal(await js(`document.body.textContent.includes('Đang kết nối lại')`), false)
  assert.deepEqual(await js('window.desktop.getConnectionSettings()'), { ok: true, data: saved ? endpoint : null })
  await js(`document.querySelector('[aria-label="Mở Cài đặt"]').click(); void 0`)
  await waitFor(() => js(`!!document.getElementById('connection-host') && !document.getElementById('connection-host').disabled`), 'settings form')
  assert.equal(await js(`document.getElementById('connection-host').value`), saved ? endpoint.host : '')
  assert.equal(await js(`document.getElementById('connection-port').value`), saved ? String(endpoint.port) : '')
  if (!saved) {
    await js(`document.querySelector('[role="dialog"] form').requestSubmit(); void 0`)
    await waitFor(() => js(`!!document.getElementById('connection-host-error') && !!document.getElementById('connection-port-error')`), 'empty fields rejected')
    assert.equal(fs.existsSync(path.join(directory, 'connection-settings.json')), false)
  }
  assert.equal(connectionAttempts, 0)
  console.log(`Production startup (${saved ? 'saved endpoint' : 'first run with configured environment'}): no socket, no automatic resume/retry; ${saved ? 'saved values require confirmation' : 'IP/port stay empty and placeholders are never submitted'} OK`)
}

app.once('quit', () => {
  if (directory.startsWith(path.join(os.tmpdir(), 'nihonquiz-startup-'))) {
    try { fs.rmSync(directory, { recursive: true, force: true }) } catch { /* Chromium can retain temporary cache files on Windows. */ }
  }
})
app.whenReady().then(run).then(() => app.quit(), error => {
  console.error('Startup integration failed:', error.name, error.message)
  app.exit(1)
})
