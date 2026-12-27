const assert = require('node:assert/strict')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const { spawn, execFileSync } = require('node:child_process')
const { createServer } = require('node:net')
const ts = require('typescript')
const { app, BrowserWindow, safeStorage } = require('electron')

const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-history-ui-'))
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
  shell(`set -e; openssl req -x509 -newkey rsa:2048 -nodes -keyout ${quote(`${folder}/key.pem`)} -out ${quote(`${folder}/cert.pem`)} -days 1 -subj '/CN=localhost' -addext 'subjectAltName=DNS:localhost,IP:127.0.0.1' 2>/dev/null; python3 -B ${quote(`${workspace}/server/sql/init_db.py`)} ${quote(`${folder}/test.sqlite`)}`)
  const command = `echo NQ_PID:$$; cd ${quote(workspace)}; exec ./server/build/nihonquiz-server --host 127.0.0.1 --port ${port} --db ${quote(`${folder}/test.sqlite`)} --tls-cert ${quote(`${folder}/cert.pem`)} --tls-key ${quote(`${folder}/key.pem`)}`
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
    fs.writeFileSync(path.join(__dirname, '../out/history-ui-server.log'), output)
  }
  try {
    await waitFor(() => { if (processError) throw processError; if (child.exitCode !== null) throw new Error('Test C server exited before listening'); return output.includes('server_listening') }, 'C TLS server readiness')
    return { config: { host: '127.0.0.1', port, serverName: 'localhost', ca: fs.readFileSync(path.join(directory, 'cert.pem')) },
      stop, count: action => output.split('\n').filter(line => line.includes(`"action":"${action}"`)).length,
      sql: sql => shell(`sqlite3 ${quote(`${folder}/test.sqlite`)} ${quote(sql)}`).trim() }
  } catch (error) { await stop(); throw error }
}

async function run() {
  const server = await fixture()
  const { TcpClient } = load('main/network/tcp-client.ts')
  const { ConnectionController } = load('main/network/connection-controller.ts')
  const { AuthController } = load('main/auth/auth-controller.ts')
  const { SessionStore } = load('main/auth/session-store.ts')
  const { HistoryController } = load('main/history/history-controller.ts')
  const { RoomExamRequests } = load('main/rooms/room-exam-requests.ts')
  const { ExamController } = load('main/exam/exam-controller.ts')
  const { RoomsController } = load('main/rooms/rooms-controller.ts')
  const { registerIpcHandlers } = load('main/ipc/ipc-handlers.ts')
  const network = new TcpClient({ client_name: 'History UI integration', client_version: '1' })
  const connection = new ConnectionController(network, () => server.config)
  const sessions = new SessionStore(path.join(directory, 'sessions'), safeStorage)
  const auth = new AuthController(network, connection, sessions)
  const history = new HistoryController(network, auth)
  const shared = new RoomExamRequests(network, auth)
  const rooms = new RoomsController(shared)
  const exam = new ExamController(shared)
  const rendererUrl = pathToFileURL(path.join(__dirname, '../out/renderer/index.html')).href
  const window = new BrowserWindow({ show: false, width: 1440, height: 1050, webPreferences: {
    backgroundThrottling: false, preload: path.join(__dirname, '../out/preload/index.js'),
    contextIsolation: true, nodeIntegration: false, sandbox: true,
  } })
  const cleanup = registerIpcHandlers(connection, () => window, rendererUrl, auth, undefined, { rooms, exam }, history)
  const js = expression => window.webContents.executeJavaScript(expression)
  const wait = expression => waitFor(() => js(expression), expression)
  const button = label => js(`(() => { const node = [...document.querySelectorAll('button')].find(node => node.textContent.trim() === ${JSON.stringify(label)}); if (!node) throw new Error('Missing button'); node.click(); })()`)
  const errors = []
  window.webContents.on('console-message', event => {
    if (event.level === 'error') errors.push(event.message)
  })
  try {
    await window.loadURL(rendererUrl)
    let connectResult
    await waitFor(async () => { connectResult = await auth.connect(); return connectResult.ok }, 'Windows → WSL verified TLS readiness')
    assert.equal(connectResult.ok, true)
    assert.equal((await auth.register({ username: 'history_ui', display_name: 'History UI', password: 'test-password-2026' })).ok, true)
    assert.equal((await auth.login({ username: 'history_ui', password: 'test-password-2026' })).ok, true)
    const user = auth.getAuthState().user
    // Populate only this disposable fixture, with enough real results to cross an API page.
    server.sql(`PRAGMA foreign_keys=ON; BEGIN IMMEDIATE;
      INSERT INTO topics(id,name) VALUES(900,'UI history');
      INSERT INTO bank_question_ids(id) VALUES(900); INSERT INTO bank_question_details(id) VALUES(900);
      INSERT INTO questions(id,entry_id,position,topic_id,difficulty,prompt_json,correct_option_position)
        VALUES(900,900,1,900,1,'{"blocks":[{"type":"text","text":"Test"}]}',1);
      INSERT INTO question_options(question_id,position,content_json) VALUES
        (900,1,'{"blocks":[{"type":"text","text":"A"}]}'),(900,2,'{"blocks":[{"type":"text","text":"B"}]}');
      WITH RECURSIVE ids(n) AS (VALUES(1001) UNION ALL SELECT n+1 FROM ids WHERE n<1105)
        INSERT INTO exams(id,mode,room_code,owner_id,easy_count,duration_seconds,created_at)
        SELECT n,CASE n%2 WHEN 0 THEN 'room' ELSE 'practice' END,
          CASE n%2 WHEN 0 THEN 'H'||n ELSE NULL END,${user.id},1,7200,unixepoch()-4000 FROM ids;
      INSERT INTO exam_sections SELECT id,1,'custom',7200 FROM exams;
      INSERT INTO exam_snapshots SELECT e.id,1,1,p.entry_id,p.payload_json FROM exams e,exam_snapshot_source p WHERE p.entry_id=900;
      UPDATE exams SET started_at=unixepoch()-3600;
      INSERT INTO answers SELECT id,${user.id},1,1 FROM exams WHERE id%2=1;
      UPDATE attempts SET submitted_at=(SELECT started_at+1700+id FROM exams WHERE id=exam_id),submit_reason='manual';
      UPDATE exams SET closed_at=started_at+1800+id;
      COMMIT;`)
    await js('location.hash = "/app/history"; void 0')
    await wait(`document.querySelector('[aria-label="Thống kê bài làm"]')?.textContent.includes('105')`)
    assert.ok(server.count('GET_HISTORY') >= 3)
    assert.equal(await js('document.querySelectorAll("tbody tr").length'), 8)
    await wait('document.querySelector("canvas")?.width > 0')
    const first = await js('document.querySelector("tbody tr").textContent')
    await button('Tiếp')
    await wait(`document.querySelector('tbody tr')?.textContent !== ${JSON.stringify(first)}`)
    for (const close of ['escape', 'button']) {
      await js(`(() => { const opener = document.querySelector('button[aria-label^="Xem kết quả"]');
        window.historyTestOpener = opener; opener.focus(); opener.click(); })()`)
      await wait('document.querySelector("[role=dialog]")?.textContent.includes("Hình thức nộp")')
      if (close === 'escape') await js('document.dispatchEvent(new KeyboardEvent("keydown",{key:"Escape",bubbles:true}))')
      else await js('document.querySelector("[data-slot=dialog-close]").click()')
      await wait('!document.querySelector("[role=dialog]")')
      await wait('document.activeElement === window.historyTestOpener')
    }
    await js(`document.querySelector('button[aria-label="Luyện tập"]').click()`)
    await wait(`document.querySelector('[aria-label="Thống kê bài làm"]')?.textContent.includes('53')`)
    assert.ok(await js('[...document.querySelectorAll("tbody tr")].every(row=>row.textContent.includes("Luyện tập"))'))
    await js(`document.querySelector('button[aria-label="Tất cả"]').click()`)
    await wait(`document.querySelector('[aria-label="Thống kê bài làm"]')?.textContent.includes('105')`)
    await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve(true))))')
    fs.writeFileSync(path.join(__dirname, '../out/history-ui-desktop.png'), (await window.webContents.capturePage()).toPNG())
    window.setSize(820, 900)
    await wait('window.innerWidth < 900')
    assert.ok(await js('document.documentElement.scrollWidth <= window.innerWidth'))
    await window.reload()
    await wait(`document.querySelector('[aria-label="Thống kê bài làm"]')?.textContent.includes('105')`)
    // Empty/error recovery uses the same real renderer/IPC/controller; private errors stay in Main.
    const original = network.sendRequest.bind(network)
    network.sendRequest = async (action, payload) => {
      if (action === 'GET_HISTORY') throw new Error('private database path')
      return original(action, payload)
    }
    await button('Tải lại')
    await wait('document.querySelector("[role=alert]")?.textContent.includes("Chưa tải được lịch sử")')
    assert.equal(await js('document.body.textContent.includes("private database path")'), false)
    network.sendRequest = original
    await button('Thử lại')
    await wait(`document.querySelector('[aria-label="Thống kê bài làm"]')?.textContent.includes('105')`)
    // Inject contract-valid extreme timestamps at the transport seam; leave the fixture DB intact.
    let extremeOnly = false
    network.sendRequest = async (action, payload) => {
      const data = await original(action, payload)
      return action !== 'GET_HISTORY' ? data : { ...data, items: data.items.map(result =>
        extremeOnly || result.exam_id === 1105 ? { ...result,
          started_at: Number.MAX_SAFE_INTEGER - 60, submitted_at: Number.MAX_SAFE_INTEGER } : result) }
    }
    await button('Tải lại')
    await wait('document.querySelector("tbody")?.textContent.includes("Không hiển thị được thời điểm")')
    await wait('document.body.textContent.includes("1 bài chưa hiển thị được ngày trên biểu đồ")')
    await js(`document.querySelector('button[aria-label^="Xem kết quả"]').click()`)
    await wait('document.querySelector("[role=dialog]")?.textContent.includes("Không hiển thị được thời điểm")')
    await js('document.querySelector("[data-slot=dialog-close]").click()')
    await wait('!document.querySelector("[role=dialog]")')
    extremeOnly = true
    await button('Tải lại')
    await wait('document.body.textContent.includes("105 bài chưa hiển thị được ngày trên biểu đồ")')
    assert.ok(await js(`document.querySelector('[aria-label="Thống kê bài làm"]')?.textContent.includes('105')`))
    assert.equal(await js('document.querySelectorAll("tbody tr").length'), 8)
    network.sendRequest = original
    assert.equal((await auth.logout()).ok, true)
    await waitFor(async () => (await auth.connect()).ok, 'Reconnect for the empty account')
    assert.equal((await auth.register({ username: 'history_empty', display_name: 'Empty history', password: 'test-password-2026' })).ok, true)
    assert.equal((await auth.login({ username: 'history_empty', password: 'test-password-2026' })).ok, true)
    await wait('location.hash === "#/app" && document.body.textContent.includes("Empty history")')
    await js('location.hash = "/app/history"; void 0')
    await wait('document.body.textContent.includes("Chưa có lịch sử làm bài")')
    assert.deepEqual(errors, [])
    console.log('History UI → Preload → IPC → Main → C TLS: 105 results, chart/filter/pagination/details/F5/responsive/error/retry/empty OK; injected extreme timestamps and Escape/close-button focus regression OK')
  } catch (error) {
    console.error('History UI failed before cleanup:', error)
    fs.writeFileSync(path.join(__dirname, '../out/history-ui-failure.png'), (await window.webContents.capturePage()).toPNG())
    fs.writeFileSync(path.join(__dirname, '../out/history-ui-failure.txt'), await js('document.body.textContent'))
    throw error
  } finally {
    window.destroy(); cleanup(); shared.dispose(); history.dispose(); auth.dispose(); await sessions.dispose()
    connection.dispose(); network.dispose(); await server.stop()
  }
}

app.once('quit', () => {
  if (directory.startsWith(path.join(os.tmpdir(), 'nihonquiz-history-ui-'))) {
    try { fs.rmSync(directory, { recursive: true, force: true }) } catch {}
  }
})
app.whenReady().then(run).then(() => app.quit(), error => { console.error(error); app.exit(1) })

