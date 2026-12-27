const assert = require('node:assert/strict')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const { spawn, execFileSync } = require('node:child_process')
const { createServer } = require('node:net')
const ts = require('typescript')
const { app, BrowserWindow, safeStorage } = require('electron')

const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-auth-ui-'))
app.setPath('userData', path.join(directory, 'electron'))
const root = path.resolve(__dirname, '../..')
const modules = new Map()
function load(file) {
  file = path.resolve(__dirname, '../src', file)
  if (modules.has(file)) return modules.get(file).exports
  const module = { exports: {} }; modules.set(file, module)
  const source = ts.transpileModule(fs.readFileSync(file, 'utf8'), {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
  }).outputText
  const localRequire = name => name.startsWith('@shared/') ? load(`shared/${name.slice(8)}.ts`)
    : name.startsWith('.') ? load(path.resolve(path.dirname(file), `${name}.ts`)) : require(name)
  new Function('exports', 'require', 'module', source)(module.exports, localRequire, module)
  return module.exports
}
const quote = value => `'${value.replaceAll("'", "'\\''")}'`
function linuxPath(value) { return process.platform === 'win32' ? `/mnt/${value[0].toLowerCase()}${value.slice(2).replaceAll('\\', '/')}` : value }
function shell(command) {
  return process.platform === 'win32'
    ? execFileSync('wsl.exe', ['-d', process.env.NIHONQUIZ_TEST_WSL ?? 'Ubuntu', '--', 'bash', '-lc', command], { timeout: 30000, encoding: 'utf8', windowsHide: true })
    : execFileSync('bash', ['-lc', command], { timeout: 30000, encoding: 'utf8' })
}
async function waitFor(check, label) {
  const deadline = Date.now() + 20000
  while (Date.now() < deadline) {
    if (await check()) return
    await new Promise(resolve => setTimeout(resolve, 25))
  }
  throw new Error(`Timed out: ${label}`)
}
async function fixture() {
  const probe = createServer()
  await new Promise((resolve, reject) => { probe.once('error', reject); probe.listen(0, '127.0.0.1', resolve) })
  const port = probe.address().port
  await new Promise(resolve => probe.close(resolve))
  const folder = linuxPath(directory), workspace = linuxPath(root)
  const serverBinary = linuxPath(path.resolve(root, process.env.NIHONQUIZ_TEST_SERVER ?? 'server/build/nihonquiz-server'))
  shell(`set -e; openssl req -x509 -newkey rsa:2048 -nodes -keyout ${quote(`${folder}/key.pem`)} -out ${quote(`${folder}/cert.pem`)} -days 1 -subj '/CN=localhost' -addext 'subjectAltName=DNS:localhost,IP:127.0.0.1' 2>/dev/null; python3 -B ${quote(`${workspace}/server/sql/init_db.py`)} ${quote(`${folder}/test.sqlite`)}`)
  const command = `echo NQ_PID:$$; cd ${quote(workspace)}; exec ${quote(serverBinary)} --host 127.0.0.1 --port ${port} --db ${quote(`${folder}/test.sqlite`)} --tls-cert ${quote(`${folder}/cert.pem`)} --tls-key ${quote(`${folder}/key.pem`)}`
  const child = process.platform === 'win32'
    ? spawn('wsl.exe', ['-d', process.env.NIHONQUIZ_TEST_WSL ?? 'Ubuntu', '--', 'bash', '-lc', command], { windowsHide: true })
    : spawn('bash', ['-lc', command])
  let output = '', pid
  const consume = bytes => { output += bytes.toString(); pid = Number(output.match(/NQ_PID:(\d+)/)?.[1]) || pid }
  child.stdout.on('data', consume); child.stderr.on('data', consume)
  let processError
  child.on('error', error => { processError = error })
  const stop = async () => {
    if (pid && child.exitCode === null) { try { shell(`kill -TERM ${pid}`) } catch { /* Already stopped. */ } }
    if (child.exitCode === null) await Promise.race([new Promise(resolve => child.once('exit', resolve)), new Promise(resolve => setTimeout(resolve, 3000))])
    if (child.exitCode === null) child.kill()
    fs.writeFileSync(path.join(__dirname, '../out/auth-ui-server.log'), output)
  }
  try {
    await waitFor(() => { if (processError) throw processError; if (child.exitCode !== null) throw new Error('Test C server exited before listening'); return output.includes('server_listening') }, 'C TLS server readiness')
    return { config: { host: '127.0.0.1', port, serverName: 'localhost', ca: fs.readFileSync(path.join(directory, 'cert.pem')) },
      stop, count: action => output.split('\n').filter(line => line.includes('"kind":"request"') && line.includes(`"action":"${action}"`)).length,
      sql: sql => shell(`sqlite3 ${quote(`${folder}/test.sqlite`)} ${quote(sql)}`).trim() }
  } catch (error) { await stop(); throw error }
}

async function run() {
  const server = await fixture()
  const { TcpClient } = load('main/network/tcp-client.ts')
  const { ConnectionController } = load('main/network/connection-controller.ts')
  const { AuthController } = load('main/auth/auth-controller.ts')
  const { SessionStore } = load('main/auth/session-store.ts')
  const { ConnectionSettingsStore } = load('main/connection-settings.ts')
  const { registerIpcHandlers } = load('main/ipc/ipc-handlers.ts')
  const network = new TcpClient({ client_name: 'auth UI integration', client_version: '1' })
  const envFile = path.join(directory, 'client.env'), settingsFile = path.join(directory, 'connection-settings.json')
  fs.writeFileSync(envFile, `NIHONQUIZ_HOST=${server.config.host}\nNIHONQUIZ_PORT=${server.config.port}\nNIHONQUIZ_SERVER_NAME=localhost\nNIHONQUIZ_CA_PATH=${path.join(directory, 'cert.pem').replaceAll('\\', '/')}\n`)
  const settings = new ConnectionSettingsStore(settingsFile, envFile, {})
  const connection = new ConnectionController(network, () => settings.loadConfig())
  const store = new SessionStore(path.join(directory, 'sessions'), safeStorage)
  const auth = new AuthController(network, connection, store)
  const rendererUrl = pathToFileURL(path.join(__dirname, '../out/renderer/index.html')).href
  const options = { show: false, width: 1280, height: 800, webPreferences: { backgroundThrottling: false,
    preload: path.join(__dirname, '../out/preload/index.js'), contextIsolation: true, nodeIntegration: false, sandbox: true,
  } }
  const window = new BrowserWindow(options)
  const cleanup = registerIpcHandlers(connection, () => window, rendererUrl, auth, settings)
  const js = expression => window.webContents.executeJavaScript(expression)
  const wait = (expression, label = expression) => waitFor(() => js(expression), label)
  const click = selector => js(`document.querySelector(${JSON.stringify(selector)}).click(); void 0`)
  const button = label => js(`(() => { const node = Array.from(document.querySelectorAll('button')).find(node => node.textContent.trim() === ${JSON.stringify(label)}); if (node.getAttribute('role') === 'tab') node.dispatchEvent(new KeyboardEvent('keydown', {key:'Enter', bubbles:true})); else node.click(); })()`)
  const fill = (id, value) => js(`(() => { const input = document.getElementById(${JSON.stringify(id)}); Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(input, ${JSON.stringify(value)}); input.dispatchEvent(new Event('input', {bubbles:true})); })()`)
  const submit = () => js(`document.querySelector('form').requestSubmit(); void 0`)
  const route = pathname => js(`location.hash = ${JSON.stringify(pathname)}; void 0`)
  const painted = () => js('new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(() => resolve(true))))')
  const password = ' password123! '
  let foreign
  try {
    await window.loadURL(rendererUrl)
    await route('/app')
    await wait(`!!document.getElementById('login-username')`, 'protected route redirects to login')
    await submit()
    await wait(`document.getElementById('login-username-error')?.textContent === 'Vui lòng nhập tên đăng nhập.'`)
    assert.equal(await js(`document.getElementById('login-password-error').textContent`), 'Vui lòng nhập mật khẩu.')
    window.setContentSize(900, 650); await painted()
    assert.equal(await js('document.documentElement.scrollWidth <= innerWidth'), true)
    window.setContentSize(1280, 800)
    await fill('login-username', 'viet_ui'); await fill('login-password', password); await submit()
    await wait(`document.querySelector('[data-sonner-toast]')?.textContent.includes('Vui lòng kết nối máy chủ để đăng nhập.')`)
    assert.equal(await js(`document.querySelector('[data-slot="auth-form-body"] [role="alert"]') === null`), true)
    assert.equal(server.count('LOGIN'), 0)
    await button('Đăng ký'); await wait(`!!document.getElementById('register-name')`)
    await fill('register-name', 'Việt thử UI'); await fill('register-username', 'viet_ui')
    await fill('register-password', password); await fill('register-confirm-password', password); await submit()
    await wait(`document.querySelector('[data-sonner-toast]')?.textContent.includes('Vui lòng kết nối máy chủ để đăng ký.')`)
    assert.equal(await js(`document.querySelectorAll('[data-sonner-toast]').length`), 1)
    assert.equal(await js(`document.querySelector('[data-slot="auth-form-body"] [role="alert"]') === null`), true)
    assert.equal(server.count('REGISTER'), 0)
    await js(`Array.from(document.querySelectorAll('[data-sonner-toast] button')).find(node => node.textContent.trim() === 'Kết nối').click(); void 0`)
    await wait(`!!document.querySelector('[role="dialog"]')`)
    await wait(`!!document.getElementById('connection-host') && !document.getElementById('connection-host').disabled`)
    assert.equal(await js(`document.getElementById('connection-host').value`), '')
    assert.equal(await js(`document.getElementById('connection-port').value`), '')
    await button('Lưu và kết nối')
    await wait(`document.getElementById('connection-host-error')?.textContent.includes('Vui lòng nhập địa chỉ')`)
    assert.equal(server.count('HELLO'), 0)
    await fill('connection-host', 'http://bad-host'); await fill('connection-port', '0'); await button('Lưu và kết nối')
    await wait(`!!document.getElementById('connection-host-error') && !!document.getElementById('connection-port-error')`)
    assert.equal(fs.existsSync(settingsFile), false)
    await fill('connection-host', server.config.host); await fill('connection-port', String(server.config.port))
    await button('Lưu và kết nối')
    await waitFor(() => connection.getConnectionStatus().state === 'connected', 'connection completed')
    await wait(`!document.querySelector('[role="dialog"]')`, 'successful connection closes settings')
    await waitFor(() => auth.getAuthState().status === 'unauthenticated', 'restore check completed')
    assert.deepEqual(new ConnectionSettingsStore(settingsFile, envFile, {}).get(), { host: server.config.host, port: server.config.port })
    assert.deepEqual(await js('window.desktop.getConnectionSettings()'), { ok: true, data: { host: server.config.host, port: server.config.port } })

    await button('Đăng ký'); await wait(`!!document.getElementById('register-name')`)
    window.setContentSize(900, 650); await painted()
    assert.equal(await js('document.documentElement.scrollWidth <= innerWidth'), true)
    window.setContentSize(1280, 800)
    await fill('register-name', '  Việt thử UI  '); await fill('register-username', 'viet_ui')
    await fill('register-password', 'あ'.repeat(43)); await fill('register-confirm-password', 'あ'.repeat(43)); await submit()
    await wait(`!!document.getElementById('register-password-error')`)
    assert.match(await js(`document.getElementById('register-password-error').textContent`), /Mật khẩu quá dài/)
    assert.doesNotMatch(await js('document.body.textContent'), /byte|UTF-8|TLS|\.env|Hàng đợi/)
    assert.equal(server.count('REGISTER'), 0)
    assert.match(await js(`document.getElementById('register-password-hint').textContent`), /Ít nhất 9 ký tự/)
    assert.ok((await js(`document.getElementById('register-password').getAttribute('aria-describedby')`)).includes('register-password-hint'))
    for (const [weakPassword, message] of [['abcdef1!', 'ít nhất 9 ký tự'], ['abcdefgh!', 'chữ số'], ['abcdefgh1', 'ký tự đặc biệt'], ['あいうえおか1!', 'ít nhất 9 ký tự']]) {
      await fill('register-password', weakPassword); await fill('register-confirm-password', weakPassword); await submit()
      await wait(`document.getElementById('register-password-error')?.textContent.includes(${JSON.stringify(message)})`)
      assert.equal(server.count('REGISTER'), 0, 'weak registration is blocked before reaching the server')
    }
    const bypassForm = await js(`window.desktop.register({username:'viet_ui',display_name:'Việt',password:'abcdefgh1'})`)
    assert.equal(bypassForm.error.code, 'INVALID_PAYLOAD')
    assert.equal(server.count('REGISTER'), 0, 'IPC also rejects an attempt that skips the form')
    await fill('register-password', password); await fill('register-confirm-password', password); await submit()
    await wait(`!!document.getElementById('login-username') && document.body.textContent.includes('Đăng ký thành công')`)
    assert.equal(auth.getAuthState().status, 'unauthenticated')
    assert.equal(server.sql("SELECT display_name FROM users WHERE username='viet_ui';"), 'Việt thử UI')
    assert.equal(server.count('LOGIN'), 0)

    await fill('login-username', 'viet_ui'); await fill('login-password', 'wrong-password'); await submit()
    await wait(`document.body.textContent.includes('Tên đăng nhập hoặc mật khẩu không đúng.')`)
    assert.equal(await js(`document.body.textContent.split('Tên đăng nhập hoặc mật khẩu không đúng.').length - 1`), 1)
    assert.equal(auth.getAuthState().status, 'unauthenticated')
    await fill('login-password', password)
    await painted(); fs.writeFileSync(path.join(__dirname, '../out/auth-login.png'), (await window.webContents.capturePage()).toPNG())
    await submit()
    await wait(`document.getElementById('home-greeting')?.textContent.includes('Việt thử UI')`)
    assert.equal(server.count('LOGIN'), 2)
    assert.equal(await js(`document.querySelector('input[type="password"]') === null`), true)
    assert.equal(await js(`typeof window.require`), 'undefined')
    assert.equal(await js(`typeof window.desktop.resumeSession`), 'undefined')
    assert.equal(await js(`localStorage.length + sessionStorage.length`), 0)
    assert.doesNotMatch(JSON.stringify(await js('window.desktop.getAuthState()')), /resume_token|expires_at|password/)
    const logins = server.count('LOGIN')
    const loaded = new Promise(resolve => window.webContents.once('did-finish-load', resolve))
    window.webContents.reload(); await loaded
    await wait(`document.getElementById('home-greeting')?.textContent.includes('Việt thử UI')`)
    assert.equal(server.count('LOGIN'), logins)

    await click('[data-slot="app-header"] [aria-label^="Tài khoản"]'); await button('Thông tin tài khoản')
    await wait(`!!document.querySelector('[role="dialog"]') && !document.body.textContent.includes('Đang tải thông tin tài khoản…')`)
    await button('Sửa tên hiển thị'); await fill('profile-name', '  Việt đã sửa  '); await button('Lưu thay đổi')
    await wait(`document.getElementById('home-greeting')?.textContent.includes('Việt đã sửa')`)
    assert.equal(server.sql("SELECT display_name FROM users WHERE username='viet_ui';"), 'Việt đã sửa')
    await button('Đóng')
    const probe = createServer()
    await new Promise(resolve => probe.listen(0, '127.0.0.1', resolve))
    const offlinePort = probe.address().port
    await new Promise(resolve => probe.close(resolve))
    await click('[aria-label="Cài đặt"]')
    await wait(`!!document.getElementById('connection-port') && !document.getElementById('connection-port').disabled`)
    await fill('connection-port', String(offlinePort)); await button('Lưu và kết nối')
    await wait(`document.querySelector('[data-sonner-toast][data-type="error"]')?.textContent.includes('kiểm tra mạng')`)
    assert.notEqual(auth.getAuthState().status, 'authenticated')
    assert.equal(settings.get().port, offlinePort)
    await wait(`!document.getElementById('connection-port').disabled`)
    await fill('connection-port', String(server.config.port)); await button('Lưu và kết nối')
    await waitFor(() => auth.getAuthState().status === 'authenticated', 'switch back resumes only the original server session')
    assert.equal(server.count('LOGIN'), logins)
    assert.equal(settings.get().port, server.config.port)
    await wait(`!document.querySelector('[role="dialog"]')`, 'restored connection closes settings')
    const generation = network.connectionGeneration
    network.handleTransportFailure(new Error('test network interruption'))
    await waitFor(() => network.connectionGeneration > generation && auth.getAuthState().status === 'authenticated', 'TLS reconnect and resume')
    await wait(`document.getElementById('home-greeting')?.textContent.includes('Việt đã sửa')`)
    assert.ok(server.count('RESUME_SESSION') >= 1); assert.equal(server.count('LOGIN'), logins)
    await painted(); fs.writeFileSync(path.join(__dirname, '../out/auth-home.png'), (await window.webContents.capturePage()).toPNG())

    foreign = new BrowserWindow(options); await foreign.loadURL(`${rendererUrl}#/login`)
    assert.equal(await foreign.webContents.executeJavaScript(`window.desktop.getAppInfo().then(() => false, () => true)`), true)
    foreign.destroy(); foreign = null
    await click('[data-slot="app-header"] [aria-label^="Tài khoản"]'); await button('Đăng xuất')
    await waitFor(() => network.state === 'disconnected', 'online logout completed')
    await wait(`!!document.getElementById('login-username')`)
    assert.equal(server.count('LOGOUT'), 1)
    assert.equal(server.sql('SELECT count(*) FROM user_sessions WHERE revoked_at IS NULL;'), '0')
    assert.equal(fs.readdirSync(path.join(directory, 'sessions')).filter(name => name.endsWith('.bin')).length, 0)

    assert.equal((await js('window.desktop.connect()')).ok, true)
    await waitFor(() => auth.getAuthState().status === 'unauthenticated', 'ready after logout')
    await fill('login-username', 'viet_ui'); await fill('login-password', password); await submit()
    await wait(`!!document.getElementById('home-greeting')`)
    server.sql('UPDATE user_sessions SET revoked_at=created_at WHERE revoked_at IS NULL;')
    // The server sweep may already redirect the UI before a profile click can occur.
    await js('window.desktop.getProfile()')
    await wait(`!!document.getElementById('login-username')`)
    assert.equal(auth.getAuthState().status, 'unauthenticated')
    console.log('Auth UI → Preload → IPC → Main → C TLS: offline toast, saved IP/port, input validation, endpoint switching/session isolation, register/login/profile, F5, reconnect/resume, private renderer, foreign sender, logout/revocation OK')
  } catch (error) {
    fs.writeFileSync(path.join(__dirname, '../out/auth-ui-failure.png'), (await window.webContents.capturePage()).toPNG())
    fs.writeFileSync(path.join(__dirname, '../out/auth-ui-failure.txt'), await js('document.body.textContent'))
    throw error
  } finally {
    cleanup(); auth.dispose(); await store.dispose(); connection.dispose(); network.dispose()
    foreign?.destroy(); window.destroy(); await server.stop()
  }
}

app.once('quit', () => {
  if (directory.startsWith(path.join(os.tmpdir(), 'nihonquiz-auth-ui-'))) {
    try { fs.rmSync(directory, { recursive: true, force: true }) } catch { /* Chromium can retain temporary cache files on Windows. */ }
  }
})
app.whenReady().then(run).then(() => app.quit(), error => {
  console.error('Auth UI integration failed:', error.name, String(error.message).replace(/[a-f0-9]{64}/g, '[redacted]'))
  app.exit(1)
})
