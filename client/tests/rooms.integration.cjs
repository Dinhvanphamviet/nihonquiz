const assert = require('node:assert/strict')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const { spawn, execFileSync } = require('node:child_process')
const { createServer, createConnection } = require('node:net')
const { createHash } = require('node:crypto')
const ts = require('typescript')
const { app, BrowserWindow, safeStorage } = require('electron')

const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-rooms-ui-'))
app.setPath('userData', path.join(directory, 'electron'))
app.on('window-all-closed', () => {})
const root = path.resolve(__dirname, '../..')
const standaloneExams = process.argv.includes('--standalone-exams') || process.env.NIHONQUIZ_TEST_STANDALONE_EXAMS === '1'
const wideBank = standaloneExams || process.env.NIHONQUIZ_TEST_WIDE_BANK === '1'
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
  shell(`sed 's/^INSERT INTO topics/INSERT OR IGNORE INTO topics/' ${quote(`${workspace}/server/sql/demo.sql`)} | sqlite3 ${quote(`${folder}/test.sqlite`)}`)
  const wide = wideBank
  const mediaRoot = wide ? `${folder}/media` : `${workspace}/server/sql`
  if (wide) shell(`mkdir -p ${quote(mediaRoot)}; cp -a ${quote(`${workspace}/server/sql/demo-assets`)} ${quote(`${mediaRoot}/demo-assets`)}; python3 -B ${quote(`${workspace}/server/sql/seed_mock_bank.py`)} ${quote(`${folder}/test.sqlite`)} --media-root ${quote(mediaRoot)} --questions-per-cell 4`)
  const command = `echo NQ_PID:$$; cd ${quote(workspace)}; exec ${quote(serverBinary)} --host 127.0.0.1 --port ${port} --db ${quote(`${folder}/test.sqlite`)} --media-root ${quote(mediaRoot)} --tls-cert ${quote(`${folder}/cert.pem`)} --tls-key ${quote(`${folder}/key.pem`)}`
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
    fs.writeFileSync(path.join(__dirname, '../out/rooms-server.log'), output)
  }
  try {
    await waitFor(() => { if (processError) throw processError; if (child.exitCode !== null) throw new Error('Test C server exited before listening'); return output.includes('server_listening') }, 'C TLS server readiness')
    await waitFor(() => new Promise(resolve => {
      const socket = createConnection({ host: '127.0.0.1', port })
      socket.setTimeout(500)
      socket.once('connect', () => { socket.destroy(); resolve(true) })
      socket.once('timeout', () => { socket.destroy(); resolve(false) })
      socket.once('error', () => { socket.destroy(); resolve(false) })
    }), 'client-side TCP endpoint readiness')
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
  const { RoomExamRequests } = load('main/rooms/room-exam-requests.ts')
  const { ExamController } = load('main/exam/exam-controller.ts')
  const { RoomsController } = load('main/rooms/rooms-controller.ts')
  const { HistoryController } = load('main/history/history-controller.ts')
  const { registerIpcHandlers } = load('main/ipc/ipc-handlers.ts')
  const network = new TcpClient({ client_name: 'rooms UI', client_version: '1' })
  const connection = new ConnectionController(network, () => server.config)
  const sessionStore = new SessionStore(path.join(directory, 'sessions'), safeStorage)
  const auth = new AuthController(network, connection, sessionStore)
  const shared = new RoomExamRequests(network, auth)
  const rooms = new RoomsController(shared)
  const exam = new ExamController(shared)
  const history = new HistoryController(network, auth)
  let listBarrier = null
  let catalogBarrier = null
  let createBarrier = null
  let joinBarrier = null
  let joinBlocked = false
  const roomCall = rooms.sendRoomRequest.bind(rooms)
  rooms.sendRoomRequest = async (action, input) => {
    if (action === 'JOIN_ROOM' && joinBarrier) { joinBlocked = true; await joinBarrier }
    const result = await roomCall(action, input)
    const barrier = listBarrier
    if (action === 'LIST_ROOMS' && barrier) await barrier
    if (action === 'LIST_TOPICS' && catalogBarrier) await catalogBarrier
    if (action === 'CREATE_ROOM' && createBarrier) await createBarrier
    return result
  }
  const peer = new TcpClient({ client_name: 'rooms peer', client_version: '1' })
  const rendererUrl = pathToFileURL(path.join(__dirname, '../out/renderer/index.html')).href
  const window = new BrowserWindow({ show: false, width: 1440, height: 950, webPreferences: {
    backgroundThrottling: false, preload: path.join(__dirname, '../out/preload/index.js'),
    contextIsolation: true, nodeIntegration: false, sandbox: true,
  } })
  const cleanup = registerIpcHandlers(connection, () => window, rendererUrl, auth, undefined, { rooms, exam }, history)
  const js = expression => window.webContents.executeJavaScript(expression)
  const wait = (expression, label = expression) => waitFor(() => js(expression), label)
  const route = pathname => js(`location.hash = ${JSON.stringify(pathname)}; void 0`)
  const button = label => js(`(() => { const node = Array.from(document.querySelectorAll('button')).find(node => node.textContent.trim() === ${JSON.stringify(label)}); if (!node) throw new Error('Button missing: ' + ${JSON.stringify(label)}); if (node.getAttribute('role') === 'tab') node.dispatchEvent(new KeyboardEvent('keydown', {key:'Enter', bubbles:true})); else node.click(); })()`)
  const fill = (id, value) => js(`(() => { const input = document.getElementById(${JSON.stringify(id)}); Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(input, ${JSON.stringify(value)}); input.dispatchEvent(new Event('input', {bubbles:true})); })()`)
  const submit = () => js('document.querySelector("form button[type=submit]").click(); void 0')
  const select = async (id, label) => {
    await js(`(() => { const node = document.getElementById(${JSON.stringify(id)}); node.focus(); node.dispatchEvent(new KeyboardEvent('keydown', {key:'ArrowDown', bubbles:true})); })()`)
    await wait(`!!document.querySelector('[role="listbox"]')`)
    await js(`(() => { const node = Array.from(document.querySelectorAll('[role="option"]')).find(node => node.textContent.trim() === ${JSON.stringify(label)}); if (!node) throw new Error('Option missing'); node.focus(); node.dispatchEvent(new KeyboardEvent('keydown', {key:'Enter', bubbles:true})); })()`)
  }
  const capture = async name => {
    await js('new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(() => resolve(true))))')
    fs.writeFileSync(path.join(__dirname, `../out/${name}.png`), (await window.webContents.capturePage()).toPNG())
  }
  const config = { exam_format: 'custom', selection_mode: 'total', jlpt_level: 'N5', topic_id: null, duration_seconds: 1800, difficulty_quotas: { '1': 1, '2': 0, '3': 0, '4': 0, '5': 0 } }
  try {
    await window.loadURL(rendererUrl)
    const opening = await auth.connect()
    assert.equal(opening.ok, true, JSON.stringify(opening))
    await waitFor(() => auth.getAuthState().status === 'unauthenticated', 'auth ready before registration')
    const registration = await auth.register({ username: 'rooms_viet', display_name: 'Việt UI', password: 'password123!' })
    assert.equal(registration.ok, true, JSON.stringify(registration))
    assert.equal((await auth.login({ username: 'rooms_viet', password: 'password123!' })).ok, true)
    await wait(`location.hash === '#/app' && !!document.querySelector('[data-slot="app-layout"]') && document.body.textContent.includes('Xin chào, Việt UI')`, 'renderer finishes authenticated redirect before opening rooms')
    await peer.connectTransport(server.config)
    await peer.sendRequest('REGISTER', { username: 'rooms_quan', display_name: 'Quân peer', password: 'password123!' })
    await peer.sendRequest('LOGIN', { username: 'rooms_quan', password: 'password123!' })
    if (standaloneExams) {
      await require('./exam-single-question-live.cjs')({ window, js, wait, waitFor, route, button, network, auth, exam, peer, rooms, server })
      return
    }
    await route('/app/rooms')
    await wait(`!!document.querySelector('[data-slot="room-card"]')`)
    await button('Đang thi')
    await wait(`document.querySelector('[data-slot="room-results"]')?.getAttribute('aria-busy') === 'false' && document.querySelector('[data-slot="room-results"]').textContent.includes('Chưa có phòng phù hợp')`)
    const geometry = () => js(`(() => {
      const results = document.querySelector('[data-slot="room-results"]').getBoundingClientRect();
      const pagination = document.querySelector('[aria-label="Phân trang phòng"]').getBoundingClientRect();
      return {top:results.top, height:results.height, paginationTop:pagination.top};
    })()`)
    const beforeSwitch = await geometry()
    let releaseList
    listBarrier = new Promise(resolve => { releaseList = resolve })
    await button('Đã kết thúc')
    await wait(`document.querySelector('[data-slot="room-results"]')?.getAttribute('aria-busy') === 'true'`)
    assert.equal(await js(`!!document.querySelector('[data-slot="room-results"] [inert]')`), true)
    assert.equal(await js(`document.querySelector('[data-slot="room-results"]').textContent.includes('Chưa có phòng phù hợp')`), true, 'pending filter keeps the previous result visible')
    assert.equal(await js(`!!document.querySelector('[data-slot="room-results"] [data-slot="page-skeleton"]')`), false, 'refresh must not replace existing results with an initial skeleton')
    assert.deepEqual(await geometry(), beforeSwitch, 'pending filter must not shift empty panel or pagination')
    listBarrier = null; releaseList()
    await wait(`document.querySelector('[data-slot="room-results"]')?.getAttribute('aria-busy') === 'false'`)
    const afterSwitch = await geometry()
    assert.equal(afterSwitch.top, beforeSwitch.top, 'completed filter must keep results aligned below tabs')
    assert.equal(afterSwitch.paginationTop, beforeSwitch.paginationTop, 'completed filter must keep pagination anchored')
    await button('Đang thi')
    await wait(`document.querySelector('[data-slot="room-results"]')?.getAttribute('aria-busy') === 'false' && document.querySelector('[data-slot="room-results"]').textContent.includes('Chưa có phòng phù hợp')`)
    const beforeEmptyRefresh = await geometry()
    listBarrier = new Promise(resolve => { releaseList = resolve })
    await button('Tải lại')
    await wait(`document.querySelector('[data-slot="room-results"]')?.getAttribute('aria-busy') === 'true'`)
    assert.deepEqual(await geometry(), beforeEmptyRefresh, 'empty refresh must not collapse its panel')
    listBarrier = null; releaseList()
    await wait(`document.querySelector('[data-slot="room-results"]')?.getAttribute('aria-busy') === 'false'`)
    assert.deepEqual(await geometry(), beforeEmptyRefresh, 'empty refresh must keep the same geometry after completion')
    await button('Tất cả')
    await wait(`document.querySelector('[data-slot="room-results"]')?.getAttribute('aria-busy') === 'false' && !!document.querySelector('[data-slot="room-card"]')`)
    const peerRoom = (await peer.sendRequest('CREATE_ROOM', { config })).room
    const peerCard = `Array.from(document.querySelectorAll('[data-slot="room-card"]')).find(node => node.textContent.includes('${peerRoom.room_code}'))`
    await wait(`(${peerCard})?.querySelector('button')?.textContent === 'Tham gia' && !(${peerCard}).querySelector('button').disabled`, 'waiting outsider can join after membership check')
    await js(`Array.from(document.querySelectorAll('[data-slot="room-card"]')).find(node => node.textContent.includes('${peerRoom.room_code}')).querySelector('button').click(); void 0`)
    await wait(`location.hash === '#/app/rooms/${peerRoom.exam_id}' && document.querySelector('[aria-label="Danh sách thành viên"]')?.textContent.includes('Việt UI')`, 'join card enters lobby')
    assert.equal(await js(`Array.from(document.querySelectorAll('button')).some(node => node.textContent.trim() === 'Bắt đầu thi')`), false)
    assert.equal((await peer.sendRequest('GET_ROOM', { exam_id: peerRoom.exam_id })).room.member_count, 2)
    await route('/app/rooms')
    await wait(`(${peerCard})?.querySelector('button')?.textContent === 'Vào phòng' && (${peerCard}).textContent.includes('Đã tham gia')`, 'joined non-owner sees enter instead of join')
    window.webContents.reload()
    await wait(`(${peerCard})?.querySelector('button')?.textContent === 'Vào phòng' && !(${peerCard}).querySelector('button').disabled`, 'F5 rediscovers existing membership from server')
    const joinsAfterJoining = server.count('JOIN_ROOM')
    await js(`(${peerCard}).querySelector('button').click(); void 0`)
    await wait(`location.hash === '#/app/rooms/${peerRoom.exam_id}' && !!document.querySelector('[aria-label="Danh sách thành viên"]')`)
    assert.equal(server.count('JOIN_ROOM'), joinsAfterJoining, 'opening an existing membership must not send JOIN_ROOM')
    await button('Rời phòng'); await button('Xác nhận'); await wait(`location.hash === '#/app/rooms'`)
    assert.equal((await peer.sendRequest('GET_ROOM', { exam_id: peerRoom.exam_id })).room.member_count, 1)
    await wait(`(${peerCard})?.querySelector('button')?.textContent === 'Tham gia'`, 'leaving restores the join action')
    await button('Tham gia bằng mã'); await fill('join-code', ` ${peerRoom.room_code.toLowerCase()} `); await submit()
    await wait(`location.hash === '#/app/rooms/${peerRoom.exam_id}' && document.querySelector('[aria-label="Danh sách thành viên"]')?.textContent.includes('Việt UI')`)
    await peer.sendRequest('START_ROOM', { exam_id: peerRoom.exam_id })
    await wait(`location.hash === '#/app/rooms/${peerRoom.exam_id}/exam' && !!document.querySelector('[data-slot="exam-question"]')`,
      'EXAM_STARTED opens the live exam for a waiting member')
    const outsiderRoom = (await peer.sendRequest('CREATE_ROOM', { config })).room
    await peer.sendRequest('START_ROOM', { exam_id: outsiderRoom.exam_id })
    const outsiderCard = `Array.from(document.querySelectorAll('[data-slot="room-card"]')).find(node => node.textContent.includes('${outsiderRoom.room_code}'))`
    await route('/app/rooms')
    await wait(`(${peerCard})?.querySelector('button')?.textContent === 'Vào phòng'`)
    await wait(`(${outsiderCard})?.querySelector('button')?.textContent === 'Đã bắt đầu' && (${outsiderCard}).querySelector('button').disabled`, 'running outsider cannot open or join')
    await peer.sendRequest('CLOSE_ROOM', { exam_id: peerRoom.exam_id })
    await peer.sendRequest('CLOSE_ROOM', { exam_id: outsiderRoom.exam_id })
    await wait(`(${peerCard})?.querySelector('button')?.textContent === 'Xem phòng'`, 'finished member can view room')
    await wait(`(${outsiderCard})?.querySelector('button')?.textContent === 'Đã kết thúc' && (${outsiderCard}).querySelector('button').disabled`, 'finished outsider cannot open room')
    await js(`(${peerCard}).querySelector('button').click(); void 0`)
    await wait(`document.body.textContent.includes('Phòng thi đã kết thúc.')`, 'finished member opens room without joining again')

    const racingRoom = (await peer.sendRequest('CREATE_ROOM', { config })).room
    const racingCard = `Array.from(document.querySelectorAll('[data-slot="room-card"]')).find(node => node.textContent.includes('${racingRoom.room_code}'))`
    await route('/app/rooms')
    await wait(`(${racingCard})?.querySelector('button')?.textContent === 'Tham gia' && !(${racingCard}).querySelector('button').disabled`)
    let releaseJoin
    const joinsBeforeStateRace = server.count('JOIN_ROOM')
    joinBarrier = new Promise(resolve => { releaseJoin = resolve })
    await js(`(${racingCard}).querySelector('button').click(); void 0`)
    await waitFor(() => joinBlocked, 'JOIN waits while owner starts room')
    await peer.sendRequest('START_ROOM', { exam_id: racingRoom.exam_id })
    joinBarrier = null; releaseJoin()
    await wait(`document.body.textContent.includes('Phòng đã bắt đầu hoặc kết thúc. Không thể tham gia, rời hoặc bắt đầu lại phòng.')`, 'state race shows the correct room-state error')
    await wait(`(${racingCard})?.querySelector('button')?.textContent === 'Đã bắt đầu' && (${racingCard}).querySelector('button').disabled`, 'state error refreshes the card instead of replaying join')
    assert.equal(server.count('JOIN_ROOM'), joinsBeforeStateRace + 1)
    await peer.sendRequest('CLOSE_ROOM', { exam_id: racingRoom.exam_id })

    await route('/app/rooms')
    await wait(`!!Array.from(document.querySelectorAll('a')).find(node => node.textContent.trim() === 'Tạo phòng')`)
    let releaseCatalog
    catalogBarrier = new Promise(resolve => { releaseCatalog = resolve })
    await js(`Array.from(document.querySelectorAll('a')).find(node => node.textContent.trim() === 'Tạo phòng').click(); void 0`)
    await wait(`!!document.querySelector('[data-slot="page-skeleton"][data-layout="form"]')`)
    assert.equal(await js(`!!document.querySelector('form button[type="submit"]')`), false, 'initial catalog load only shows the form skeleton')
    const createsBeforeCatalog = server.count('CREATE_ROOM')
    const createGeometry = () => js(`(() => {
      const fieldset = document.querySelector('form fieldset').getBoundingClientRect();
      const summary = document.querySelector('form aside').getBoundingClientRect();
      return {top:fieldset.top, height:fieldset.height, bottom:fieldset.bottom, summaryTop:summary.top, summaryBottom:summary.bottom};
    })()`)
    catalogBarrier = null; releaseCatalog()
    await wait(`document.querySelector('[data-slot="room-catalog-status"]')?.getAttribute('data-loading') === 'false'`)
    assert.equal(await js(`!!document.querySelector('[data-slot="page-skeleton"]')`), false, 'catalog response replaces the initial skeleton')
    assert.equal(server.count('CREATE_ROOM'), createsBeforeCatalog, 'loading the catalog must not create a room')
    assert.equal(await js(`document.querySelector('aside[aria-label="Tóm tắt phòng thi"] h3')?.textContent`), 'Xem lại trước khi tạo')
    assert.equal(await js(`document.querySelector('[data-slot="room-summary-total"]').textContent.startsWith('5')`), true)
    await wait(`!!document.getElementById('difficulty-0') && !document.querySelector('form button[type="submit"]')?.disabled`)
    await wait(`!document.body.textContent.includes('Đang tải danh mục…')`)
    await fill('difficulty-0', '0'); const count = server.count('CREATE_ROOM'); await submit()
    await wait(`document.body.textContent.includes('Tổng số câu phải lớn hơn 0')`); assert.equal(server.count('CREATE_ROOM'), count)
    await fill('difficulty-0', '999'); await submit()
    await wait(`document.querySelector('[data-sonner-toast][data-type="error"]')?.textContent.includes('Kho câu hỏi chưa đủ')`)
    const beforeCreateRetry = await createGeometry()
    let releaseCreate
    createBarrier = new Promise(resolve => { releaseCreate = resolve })
    await submit()
    await wait(`Array.from(document.querySelectorAll('form button')).some(node => node.textContent.trim() === 'Đang tạo phòng…')`)
    assert.deepEqual(await createGeometry(), beforeCreateRetry, 'retrying a failed create must not remove the existing error and collapse the form')
    createBarrier = null; releaseCreate()
    await wait(`Array.from(document.querySelectorAll('form button')).some(node => node.textContent.trim() === 'Tạo phòng thi' && !node.disabled)`)
    assert.deepEqual(await createGeometry(), beforeCreateRetry, 'repeated server validation error must not bounce the bottom of the form')
    await fill('difficulty-0', '1')
    await wait(`document.querySelector('[data-slot="room-summary-total"]').textContent.startsWith('1')`)
    await capture('rooms-create'); await submit()
    await wait(`!!document.querySelector('[aria-label="Danh sách thành viên"]') && document.body.textContent.includes('Phòng đã sẵn sàng để bắt đầu.')`, 'UI creates owner room')
    const ownerRoomId = Number((await js('location.hash')).split('/').pop())
    const ownerRoomCode = server.sql(`SELECT room_code FROM exams WHERE id=${ownerRoomId};`)
    await peer.sendRequest('JOIN_ROOM', { room_code: ownerRoomCode })
    server.sql(`WITH RECURSIVE n(x) AS (SELECT 1000 UNION ALL SELECT x+1 FROM n WHERE x<1024) INSERT INTO users(id,username,display_name,password_hash) SELECT x,'fixture_'||x,'Thành viên '||x,'disabled-demo-account' FROM n; INSERT INTO attempts(exam_id,user_id) SELECT ${ownerRoomId},id FROM users WHERE id BETWEEN 1000 AND 1024;`)
    await button('Tải lại')
    await wait(`document.querySelector('[aria-label="Danh sách thành viên"]')?.children.length === 20`)
    await button('Tiếp'); await wait(`document.querySelector('[aria-label="Phân trang thành viên"] [aria-current="page"]')?.textContent === '2'`)
    assert.equal(await js(`document.querySelector('[aria-label="Danh sách thành viên"]').children.length`), 7)
    await button('Trước'); await wait(`document.querySelector('[aria-label="Phân trang thành viên"] [aria-current="page"]')?.textContent === '1'`)
    await capture('rooms-lobby')
    await button('Bắt đầu thi'); await button('Xác nhận')
    await wait(`location.hash === '#/app/rooms/${ownerRoomId}/exam' && !!document.querySelector('[data-slot="exam-question"]')`,
      'confirmed START_ROOM opens the live exam for its owner')
    const ownerCode = server.sql(`SELECT room_code FROM exams WHERE id=${ownerRoomId};`)
    const ownerCard = `Array.from(document.querySelectorAll('[data-slot="room-card"]')).find(node => node.textContent.includes('${ownerCode}'))`
    await route('/app/rooms')
    await wait(`(${ownerCard})?.querySelector('button')?.textContent === 'Vào phòng' && !(${ownerCard}).querySelector('button').disabled`, 'running owner card says enter instead of open')
    await js(`(${ownerCard}).querySelector('button').click(); void 0`)
    await wait(`!!document.querySelector('[aria-label="Danh sách thành viên"]') && document.body.textContent.includes('Bài thi đang diễn ra.')`)
    await peer.sendRequest('SUBMIT_EXAM', { exam_id: ownerRoomId })
    await wait(`Array.from(document.querySelectorAll('[aria-label="Danh sách thành viên"] li')).some(node => node.textContent.includes('Quân peer') && node.textContent.includes('Đã nộp'))`,
      'owner sees submission status through ROOM_UPDATED without manual refresh')
    await roomCall('SUBMIT_EXAM', { exam_id: ownerRoomId })
    await route('/app/rooms')
    await route(`/app/rooms/${ownerRoomId}`)
    await wait(`!!Array.from(document.querySelectorAll('a')).find(node => node.textContent.trim() === 'Xem kết quả' && node.getAttribute('href') === '#/app/rooms/${ownerRoomId}/result')`,
      'submitted owner returns to lobby with personal result action while room is running')
    assert.equal(await js(`Array.from(document.querySelectorAll('a')).some(node => node.textContent.trim() === 'Vào làm bài')`), false)
    await button('Tiếp')
    await wait(`document.querySelector('[aria-label="Phân trang thành viên"] [aria-current="page"]')?.textContent === '2'`)
    await wait(`Array.from(document.querySelectorAll('a')).some(node => node.textContent.trim() === 'Xem kết quả')`,
      'personal result action survives pagination when the current user is not visible')
    await button('Kết thúc phòng'); await button('Xác nhận')
    await wait(`document.body.textContent.includes('Phòng thi đã kết thúc.')`)
    assert.equal(server.sql(`SELECT status FROM (SELECT CASE WHEN closed_at IS NOT NULL THEN 'finished' ELSE 'running' END AS status FROM exams WHERE id=${ownerRoomId});`), 'finished')
    await route('/app/rooms')
    await wait(`(${ownerCard})?.querySelector('button')?.textContent === 'Xem phòng' && !(${ownerCard}).querySelector('button').disabled`, 'finished owner card must say view')
    await js(`(${ownerCard}).querySelector('button').click(); void 0`)
    await wait(`document.body.textContent.includes('Phòng thi đã kết thúc.')`)
    assert.equal(await js(`Array.from(document.querySelectorAll('button')).some(node => ['Bắt đầu thi','Kết thúc phòng'].includes(node.textContent.trim()))`), false, 'viewing a finished owner room cannot reopen it')

    await route('/app/rooms/create'); await wait(`!!document.getElementById('room-kind') && !document.body.textContent.includes('Đang tải danh mục…')`)
    await js(`document.getElementById('room-kind').click()`)
    await wait(`!!document.querySelector('[role="listbox"]')`)
    assert.equal(await js(`document.querySelector('[role="listbox"]').textContent.includes('JLPT')`), false)
    await window.webContents.sendInputEvent({type:'keyDown',keyCode:'Escape'})
    await wait(`!document.querySelector('[role="listbox"]')`)
    await select('room-kind', 'Theo dạng câu hỏi')
    assert.equal(await js(`document.getElementById('room-duration').readOnly`), false)
    assert.equal(await js(`document.getElementById('room-duration').value`), '30')
    await wait(`Array.from(document.querySelectorAll('button')).some(node => node.textContent.trim() === 'Thêm dạng câu hỏi' && !node.disabled)`)
    await button('Thêm dạng câu hỏi')
    await wait(`!!document.getElementById('quantity-0')`)
    assert.match(await js(`document.querySelector('[data-slot="room-summary-units"]').textContent`), /1 câu độc lập/)
    await submit()
    await wait(`!!document.querySelector('[aria-label="Danh sách thành viên"]') && document.body.textContent.includes('Theo dạng câu hỏi')`, 'by_type uses live catalog')
    const typedRoomId = Number((await js('location.hash')).split('/').pop())
    assert.equal(server.sql(`SELECT selection_mode FROM exams WHERE id=${typedRoomId};`), 'by_type')
    const joinsBefore = server.count('JOIN_ROOM'), createsBefore = server.count('CREATE_ROOM'), startsBefore = server.count('START_ROOM')
    window.webContents.reload()
    await wait(`!!document.querySelector('[aria-label="Danh sách thành viên"]') && location.hash === '#/app/rooms/${typedRoomId}'`, 'F5 restores read state')
    network.disconnectTransport()
    await waitFor(() => auth.getAuthState().status === 'authenticated' && network.state === 'connected', 'session resumed')
    await wait(`!!document.querySelector('[aria-label="Danh sách thành viên"]') && document.body.textContent.includes('Phòng đã sẵn sàng để bắt đầu.')`)
    assert.equal(server.count('JOIN_ROOM'), joinsBefore); assert.equal(server.count('CREATE_ROOM'), createsBefore); assert.equal(server.count('START_ROOM'), startsBefore)

    for (let n = 0; n < 8; n++) await peer.sendRequest('CREATE_ROOM', { config })
    await route('/app/rooms'); await wait(`document.querySelectorAll('[data-slot="room-card"]').length === 6`)
    await button('Đang chờ'); await wait(`document.querySelectorAll('[data-slot="room-card"]').length === 6 && !Array.from(document.querySelectorAll('button')).find(node=>node.textContent.trim()==='Tiếp').disabled`)
    await button('Tiếp'); await wait(`document.querySelector('[aria-label="Phân trang phòng"] [aria-current="page"]')?.textContent === '2'`)
    await peer.sendRequest('CREATE_ROOM', { config })
    await wait(`document.querySelector('[aria-label="Phân trang phòng"] [aria-current="page"]')?.textContent === '1'`, 'list event resets offset')
    assert.equal(await js(`document.querySelector('[role="tab"][data-state="active"]').textContent`), 'Đang chờ')
    await capture('rooms-list')
    window.setContentSize(900, 650); await js('new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(() => resolve(true))))')
    assert.equal(await js('document.documentElement.scrollWidth <= innerWidth'), true)
    await route('/app/rooms/create'); await wait(`!!document.getElementById('room-kind')`)
    assert.equal(await js('document.documentElement.scrollWidth <= innerWidth'), true)
    if (wideBank) {
      for (const level of ['N1', 'N2', 'N3', 'N4', 'N5']) {
        console.log(`Wide bank: checking ${level} 50-question room`)
        const catalog = await peer.sendRequest('LIST_QUESTION_TYPES', { jlpt_level: level, topic_id: null, limit: 100, offset: 0 })
        assert.equal(catalog.items.length, Number(server.sql(`SELECT count(*) FROM jlpt_level_question_types WHERE jlpt_level='${level}';`)))
        const { duration_seconds, ...jlptConfig } = { ...config, exam_format: 'jlpt', jlpt_level: level,
          difficulty_quotas: { '1': 10, '2': 10, '3': 10, '4': 10, '5': 10 } }
        const room = (await peer.sendRequest('CREATE_ROOM', { config: jlptConfig })).room
        const startAt = Date.now()
        const started = (await peer.sendRequest('START_ROOM', { exam_id: room.exam_id })).exam
        console.log(`Wide bank: ${level} START_ROOM completed in ${Date.now() - startAt} ms`)
        assert.equal(started.question_count, 50)
        assert.equal(started.sections.length, Number(server.sql(`SELECT count(*) FROM jlpt_test_sections WHERE jlpt_level='${level}';`)))
        await peer.sendRequest('CLOSE_ROOM', { exam_id: room.exam_id })
      }
      const topicId = Number(server.sql("SELECT id FROM topics WHERE name='Từ vựng';"))
      console.log('Wide bank: checking custom 50-question room with topic filter')
      const custom = (await peer.sendRequest('CREATE_ROOM', { config: { ...config, topic_id: topicId,
        difficulty_quotas: { '1': 10, '2': 10, '3': 10, '4': 10, '5': 10 } } })).room
      assert.equal((await peer.sendRequest('START_ROOM', { exam_id: custom.exam_id })).exam.question_count, 50)
      await peer.sendRequest('CLOSE_ROOM', { exam_id: custom.exam_id })
      for (const [questionType, kind] of [['listening_quick', 'audio'], ['reading_information', 'image']]) {
        console.log(`Wide bank: checking ${questionType} single-question start and ${kind}`)
        const typedTopicId=Number(server.sql(`SELECT id FROM topics WHERE name='${kind==='audio'?'Nghe hiểu':'Đọc hiểu'}';`))
        const typed = (await peer.sendRequest('CREATE_ROOM', { config: {
          exam_format: 'custom', selection_mode: 'by_type', jlpt_level: 'N5', topic_id: typedTopicId, duration_seconds: 1800,
          type_quotas: [{ question_type: questionType, difficulty: 1, quantity: 2 }],
        } })).room
        const typedStarted=(await peer.sendRequest('START_ROOM', { exam_id: typed.exam_id })).exam
        assert.equal(typedStarted.question_count,2)
        const section = await peer.sendRequest('GET_EXAM_SECTION', { exam_id: typed.exam_id, section_position: 1, after_position: 0, limit: 10 })
        assert.equal(section.items.length, 2)
        assert.equal(section.items.length,typedStarted.question_count)
        const asset = section.items.flatMap(question => question.assets).find(asset => asset.kind === kind)
        assert.ok(asset, `seeded ${kind} is in the public snapshot`)
        const chunks = []
        for (let offset = 0; ;) {
          const chunk = await peer.sendRequest('GET_ASSET', { exam_id: typed.exam_id, asset_id: asset.id, offset, length: 49152 })
          assert.equal(chunk.offset, offset)
          const bytes = Buffer.from(chunk.data_base64, 'base64'); chunks.push(bytes); offset += bytes.length
          if (chunk.eof) break
          assert.ok(bytes.length > 0)
        }
        const bytes = Buffer.concat(chunks)
        assert.equal(bytes.length, asset.byte_size)
        assert.equal(createHash('sha256').update(bytes).digest('hex'), asset.sha256)
        await peer.sendRequest('CLOSE_ROOM', { exam_id: typed.exam_id })
      }
      console.log('Wide mock bank: 83 level/type pairs, N1–N5 JLPT 50-question starts, custom topic quotas, single-question selection and binary image/audio SHA-256 round trips OK')
    }
    console.log('T13 Electron → Preload → IPC → Main → C TLS: membership-aware cards including F5/leave and locked outsiders, stable filter geometry, real catalog, create total/by_type, join card/code, owner start/close, two-client events, pagination/filter reset, reconnect without write replay, responsive layout OK')
  } catch (error) {
    console.error('Rooms case failed before cleanup:', error.stack)
    if (error.request) console.error('Failed request action:', error.request.action, 'code:', error.code)
    await capture('rooms-failure')
    fs.writeFileSync(path.join(__dirname, '../out/rooms-failure.txt'), await js('document.body.textContent'))
    throw error
  } finally {
    window.destroy(); cleanup(); shared.dispose(); history.dispose(); auth.dispose(); await sessionStore.dispose(); connection.dispose(); network.dispose(); peer.dispose(); await server.stop()
  }
}
app.once('quit', () => {
  if (directory.startsWith(path.join(os.tmpdir(), 'nihonquiz-rooms-ui-'))) {
    try { fs.rmSync(directory, { recursive: true, force: true }) } catch {}
  }
})
app.whenReady().then(run).then(() => app.quit(), error => {
  console.error('Rooms UI integration failed:', error.stack)
  app.exit(1)
})

