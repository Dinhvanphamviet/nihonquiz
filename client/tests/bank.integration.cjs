const assert = require('node:assert/strict')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const { spawn, execFileSync } = require('node:child_process')
const { createServer } = require('node:net')
const ts = require('typescript')
const { app, BrowserWindow, safeStorage } = require('electron')

const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'nihonquiz-bank-ui-'))
// Test cleanup destroys the last window before run() settles; keep the exit code explicit.
app.on('window-all-closed',()=>{})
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
  fs.mkdirSync(path.join(directory, 'media'))
  const folder = linuxPath(directory), workspace = linuxPath(root)
  shell(`set -e; openssl req -x509 -newkey rsa:2048 -nodes -keyout ${quote(`${folder}/key.pem`)} -out ${quote(`${folder}/cert.pem`)} -days 1 -subj '/CN=localhost' -addext 'subjectAltName=DNS:localhost,IP:127.0.0.1' 2>/dev/null; sqlite3 ${quote(`${folder}/test.sqlite`)} < ${quote(`${workspace}/server/sql/schema.sql`)}`)
  const command = `echo NQ_PID:$$; cd ${quote(workspace)}; exec ./server/build/nihonquiz-server --host 127.0.0.1 --port ${port} --db ${quote(`${folder}/test.sqlite`)} --tls-cert ${quote(`${folder}/cert.pem`)} --tls-key ${quote(`${folder}/key.pem`)} --media-root ${quote(`${folder}/media`)}`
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
    fs.writeFileSync(path.join(__dirname, '../out/bank-ui-server.log'), output)
  }
  try {
    await waitFor(() => { if (processError) throw processError; if (child.exitCode !== null) throw new Error('Test C server exited before listening'); return output.includes('server_listening') }, 'C TLS server readiness')
    return { config: { host: '127.0.0.1', port, serverName: 'localhost', ca: fs.readFileSync(path.join(directory, 'cert.pem')) },
      stop, count: action => output.split('\n').filter(line => line.includes(`"action":"${action}"`)).length,
      sql: sql => shell(`sqlite3 -cmd '.timeout 5000' ${quote(`${folder}/test.sqlite`)} ${quote(sql)}`).trim() }
  } catch (error) { await stop(); throw error }
}


async function run() {
  const server = await fixture()
  const { TcpClient } = load('main/network/tcp-client.ts')
  const { ConnectionController } = load('main/network/connection-controller.ts')
  const { AuthController } = load('main/auth/auth-controller.ts')
  const { SessionStore } = load('main/auth/session-store.ts')
  const { BankController } = load('main/bank/bank-controller.ts')
  const { registerIpcHandlers } = load('main/ipc/ipc-handlers.ts')
  const network = new TcpClient({client_name:'Bank admin UI integration',client_version:'1'})
  const connection = new ConnectionController(network,()=>server.config)
  const sessions = new SessionStore(path.join(directory,'sessions'),safeStorage)
  const auth = new AuthController(network,connection,sessions), bank = new BankController(network,auth)
  const rendererUrl = pathToFileURL(path.join(__dirname,'../out/renderer/index.html')).href
  const options={show:false,width:1440,height:1000,webPreferences:{backgroundThrottling:false,
    preload:path.join(__dirname,'../out/preload/index.js'),contextIsolation:true,nodeIntegration:false,sandbox:true}}
  const window=new BrowserWindow(options)
  const cleanup=registerIpcHandlers(connection,()=>window,rendererUrl,auth,undefined,undefined,undefined,bank)
  const js=async expression=>{try{return await window.webContents.executeJavaScript(expression)}catch(error){console.error('UI expression failed:',expression.slice(0,200));throw error}}
  const wait=expression=>waitFor(()=>js(expression),expression)
  const button=async label=>{const labels=JSON.stringify(['Lưu câu hỏi','Lưu nhóm'].includes(label)?[label,'Lưu và sử dụng']:label==='Thêm câu hỏi'?[label,'Thêm câu hỏi cho bài đọc']:[label]);await wait(`!![...document.querySelectorAll('button')].find(node=>${labels}.includes(node.textContent.trim()) && !node.matches(':disabled'))`);return js(`(()=>{[...document.querySelectorAll('button')].find(node=>${labels}.includes(node.textContent.trim()) && !node.matches(':disabled')).click()})()`)}
  const route=async pathname=>{await js(`location.hash=${JSON.stringify(pathname)};void 0`);await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')}
  const fill=async(selector,value)=>{await wait(`!!document.querySelector(${JSON.stringify(selector)})`);return js(`(()=>{const input=document.querySelector(${JSON.stringify(selector)});const prototype=input.tagName==='TEXTAREA'?HTMLTextAreaElement.prototype:input.tagName==='SELECT'?HTMLSelectElement.prototype:HTMLInputElement.prototype;Object.getOwnPropertyDescriptor(prototype,'value').set.call(input,${JSON.stringify(value)});input.dispatchEvent(new Event(input.tagName==='SELECT'?'change':'input',{bubbles:true}))})()`)}
  // Trusted Chromium mouse/keyboard input: exercise the rendered shadcn popup, not a value setter.
  window.webContents.debugger.attach('1.3')
  const mouseClick=async selector=>{
    await wait(`!!document.querySelector(${JSON.stringify(selector)}) && !document.querySelector(${JSON.stringify(selector)}).matches(':disabled')`)
    const point=await js(`(async()=>{const node=document.querySelector(${JSON.stringify(selector)});node.focus({preventScroll:true});for(let i=0;i<20;i++){node.scrollIntoView({block:'center',behavior:'instant'});await new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));const r=node.getBoundingClientRect(),x=r.x+r.width/2,y=r.y+r.height/2,hit=document.elementFromPoint(x,y);if(hit && node.contains(hit))return {x,y}}throw new Error('Mouse target is not visible: '+${JSON.stringify(selector)})})()`)
    await window.webContents.debugger.sendCommand('Input.dispatchMouseEvent',{type:'mouseMoved',...point})
    await window.webContents.debugger.sendCommand('Input.dispatchMouseEvent',{type:'mousePressed',button:'left',clickCount:1,...point})
    await window.webContents.debugger.sendCommand('Input.dispatchMouseEvent',{type:'mouseReleased',button:'left',clickCount:1,...point})
  }
  const key=async(key,code,number)=>{
    await window.webContents.debugger.sendCommand('Input.dispatchKeyEvent',{type:'keyDown',key,code,windowsVirtualKeyCode:number})
    await window.webContents.debugger.sendCommand('Input.dispatchKeyEvent',{type:'keyUp',key,code,windowsVirtualKeyCode:number})
  }
  const chooseFilter=async(label,text,settled=true,confirmation)=>{
    if(settled)await bankSettled()
    await mouseClick(`[role="combobox"][aria-label="${label}"]`)
    await wait('document.querySelectorAll(`[role="listbox"] [role="option"]`).length>0')
    await js(`window.filterOption=[...document.querySelectorAll('[role="listbox"] [role="option"]')].find(node=>node.textContent.trim()===${JSON.stringify(text)});if(!filterOption)throw new Error('Missing filter option');filterOption.setAttribute('data-filter-target','true');void 0`)
    await mouseClick('[data-filter-target="true"]')
    await wait('!document.querySelector(`[role="listbox"]`)')
    if(confirmation){await wait('!!document.querySelector(`[role="alertdialog"]`)');await button(confirmation)}
    await wait(`document.querySelector('[role="combobox"][aria-label="${label}"]').textContent.trim()===${JSON.stringify(text)}`)
  }
  const chooseKind=(value,settled=true)=>chooseFilter('Lọc loại nội dung',value==='single'?'Câu đơn':value==='group'?'Nhóm câu hỏi':'Tất cả loại nội dung',settled)
  const chooseEditor=(label,text,confirmation)=>chooseFilter(label,text,false,confirmation)
  const bankSettled=()=>wait('![...document.querySelectorAll("button")].find(node=>node.textContent.trim()==="Tải lại kho").disabled')
  const errors=[]
  window.webContents.on('console-message',event=>{if(event.level==='error')errors.push(event.message)})
  let foreign
  try {
    await window.loadURL(rendererUrl)
    await waitFor(async()=>(await auth.connect()).ok,'TLS ready')
    assert.equal((await auth.register({username:'bank_ui',display_name:'Biên soạn',password:'test-password-2026'})).ok,true)
    assert.equal((await auth.login({username:'bank_ui',password:'test-password-2026'})).ok,true)
    await wait('location.hash==="#/app"')
    assert.equal(await js('!!document.querySelector(`a[aria-label="Quản lý kho"]`)'),false)
    assert.equal((await js('window.desktop.listBankGroups({})')).error.code,'FORBIDDEN')
    await route('/app/bank');await wait('location.hash==="#/app"')
    const user=auth.getAuthState().user
    server.sql(`UPDATE users SET role='admin' WHERE id=${user.id};`)
    assert.equal((await auth.getProfile()).ok,true)
    await wait('!!document.querySelector(`a[aria-label="Quản lý kho"]`)')
    server.sql("INSERT INTO topics(name) VALUES('Nghe hiểu'),('Đọc hiểu'),('Ngữ pháp'),('Từ vựng');")
    const topic=Number(server.sql("SELECT id FROM topics WHERE name='Từ vựng';"))
    await route('/app/bank/topics')
    await wait('location.hash==="#/app/bank"')
    assert.equal(await js('!!document.querySelector(`a[href="#/app/bank/topics"]`)'),false)
    assert.equal(await js('typeof window.desktop.createBankTopic'), 'undefined')
    assert.equal(await js('typeof window.desktop.updateBankTopic'), 'undefined')
    if(process.argv.includes('--topics-confirm')){
      await js('window.confirm=()=>{throw new Error("Native confirm must not be used")};void 0')
      await route('/app/bank/questions/new')
      await wait('!!document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`)')
      await fill('textarea[aria-label="Câu 1 văn bản 1"]','Giữ nguyên bản nháp')
      await button('Danh sách câu hỏi')
      await wait('!!document.querySelector(`[role="alertdialog"]`)')
      assert.equal(await js('document.querySelector(`[role="alertdialog"]`).textContent.includes("Bạn chưa lưu thay đổi")'),true)
      assert.equal(await js('document.activeElement.textContent'),'Ở lại')
      await button('Ở lại')
      await wait('!document.querySelector(`[role="alertdialog"]`)')
      assert.equal(await js('document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`).value'),'Giữ nguyên bản nháp')
      await button('Danh sách câu hỏi')
      await wait('!!document.querySelector(`[role="alertdialog"]`)')
      window.webContents.sendInputEvent({type:'keyDown',keyCode:'Escape'});window.webContents.sendInputEvent({type:'keyUp',keyCode:'Escape'})
      await wait('!document.querySelector(`[role="alertdialog"]`)')
      assert.equal(await js('document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`).value'),'Giữ nguyên bản nháp')
      await button('Danh sách câu hỏi')
      await wait('!!document.querySelector(`[role="alertdialog"]`)')
      await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
      fs.writeFileSync(path.join(__dirname,'../out/bank-confirm-dialog.png'),(await window.webContents.capturePage()).toPNG())
      await button('Bỏ thay đổi và rời')
      await wait('location.hash==="#/app/bank"')
      assert.equal(await js('!!document.querySelector(`a[href="#/app/bank/topics"]`)'),false)
      const topics=await js('window.desktop.listBankTopics({})')
      assert.deepEqual(topics.data.items.map(t=>t.name).sort(),['Từ vựng','Ngữ pháp','Đọc hiểu','Nghe hiểu'].sort())
      assert.deepEqual(errors,[])
      console.log('Fixed topics and styled confirmation: no topic tab/write APIs, old URL redirects, cancel/Escape keep draft, explicit discard leaves, cancel receives focus, no native confirm OK')
      return
    }
    if(process.argv.includes('--choice-confirm')){
      const group={instructions:{blocks:[]},transcript:null,difficulty:1,is_active:false,stimuli:[],questions:[{position:1,topic_id:Number(server.sql("SELECT id FROM topics WHERE name='Nghe hiểu';")),difficulty:1,jlpt_level:'N1',question_type:'listening_integrated',prompt:{blocks:[{type:'text',text:'質問'}]},target_ref_id:null,correct_option_position:1,is_active:true,options:[1,2,3,4].map(position=>({position,presentation:'content',content:{blocks:[{type:'text',text:'答え'+position}]}}))}]}
      const created=await js(`window.desktop.createBankGroup({group:${JSON.stringify(group)}})`)
      assert.equal(created.ok,true,JSON.stringify(created))
      await route(`/app/bank/groups/${created.data.group_id}`)
      await wait('!!document.querySelector(`[aria-label="Cách hiển thị lựa chọn câu 1"]`)')
      await chooseEditor('Cách hiển thị lựa chọn câu 1','Phương án trong audio, chỉ hiện số','Đồng ý')
      await wait('document.querySelectorAll(`[data-slot="question-author"] input[type="radio"]`).length===4 && document.querySelectorAll(`textarea[aria-label^="Câu 1 lựa chọn"]`).length===0')
      console.log('Listening choice mode: dropdown waits for styled confirmation and converts only after acceptance OK')
      return
    }
    if(process.argv.includes('--preview-media')){
      const files=[]
      for(const [kind,file,media_type] of [['audio','quick-response-v1.wav','audio/wav'],['image','library-hours-v1.png','image/png']]){
        const bytes=fs.readFileSync(path.join(root,'server/sql/demo-assets',file)).toString('base64')
        const uploaded=await js(`window.desktop.uploadBankAsset({kind:${JSON.stringify(kind)},media_type:${JSON.stringify(media_type)},bytes:Uint8Array.from(atob(${JSON.stringify(bytes)}),c=>c.charCodeAt(0))})`)
        assert.equal(uploaded.ok,true,JSON.stringify(uploaded));files.push({kind,id:uploaded.data.id})
      }
      await route('/app/bank/assets')
      await wait('document.querySelectorAll("article").length===2')
      await js('window.bankUrls=new Set();const make=URL.createObjectURL.bind(URL),drop=URL.revokeObjectURL.bind(URL);URL.createObjectURL=blob=>{const url=make(blob);bankUrls.add(url);return url};URL.revokeObjectURL=url=>{bankUrls.delete(url);drop(url)};void 0')
      for(const file of files){
        await js(`(()=>{const card=[...document.querySelectorAll('article')].find(n=>n.textContent.includes(${JSON.stringify(file.id)}));[...card.querySelectorAll('button')].find(n=>n.textContent.trim()==='Xem tệp').setAttribute('data-preview-file','true')})()`)
        await mouseClick('[data-preview-file="true"]')
        if(file.kind==='audio'){
          await wait('document.querySelector(`[data-slot="bank-media-preview"] audio`)?.readyState>=1')
          await window.webContents.executeJavaScript('(()=>{const audio=document.querySelector("audio");audio.muted=true;return audio.play()})()',true)
          await wait('document.querySelector("audio").currentTime>0.05&&!document.querySelector("audio").paused')
          await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
          fs.writeFileSync(path.join(__dirname,'../out/bank-media-audio-playing.png'),(await window.webContents.capturePage()).toPNG())
        }else await wait('document.querySelector(`[data-slot="bank-media-preview"] img`)?.naturalWidth>0')
        assert.equal(await js('!!document.querySelector("article audio, article img")'),false)
        await key('Escape','Escape',27)
        await wait('!document.querySelector(`[data-slot="bank-media-preview"]`)&&bankUrls.size===0')
        await js('document.querySelector(`[data-preview-file="true"]`).removeAttribute("data-preview-file")')
      }
      assert.deepEqual(errors,[])
      console.log('Media preview real TLS: WAV decoded and played with advancing time (muted test), PNG decoded, modal-only media and Escape/URL cleanup OK')
      return
    }
    if(process.argv.includes('--reading-text')){
      await require('./bank-reading-text.cjs')({js,wait,button,route,fill,chooseEditor,mouseClick,window,server,root})
      assert.deepEqual(errors,[])
      return
    }
    if(process.argv.includes('--authoring-mode')){
      await require('./bank-authoring-mode.cjs')({js,wait,button,route,fill,chooseEditor,mouseClick,window,root})
      assert.deepEqual(errors,[])
      return
    }
    if(process.argv.includes('--listening-question')){
      await require('./bank-listening-question.cjs')({js,wait,button,route,fill,chooseEditor,mouseClick,window,server,root})
      assert.deepEqual(errors,[])
      return
    }
    if(process.argv.includes('--group-editors')){
      await require('./bank-group-editors.cjs')({js,wait,button,route,fill,chooseEditor,mouseClick,window,server})
      assert.deepEqual(errors,[])
      return
    }
    if(process.argv.includes('--new-type')){
      await require('./bank-new-type.cjs')({js,wait,button,route,fill,chooseEditor,mouseClick,key,window,server})
      assert.deepEqual(errors,[])
      return
    }
    if(process.argv.includes('--instructions')){
      await require('./bank-instructions.cjs')({js,wait,button,route,fill,chooseEditor,mouseClick,key,window,server,root})
      assert.deepEqual(errors,[])
      return
    }
    if(process.argv.includes('--composition')){
      await require('./bank-composition.cjs')({js,wait,button,route,fill,chooseEditor,mouseClick,key,window,server,network})
      assert.deepEqual(errors,[])
      return
    }
    if(process.argv.includes('--simple-text')){
      await require('./bank-simple-text.cjs')({js,wait,button,route,fill,chooseEditor,mouseClick,window,server,topic})
      assert.deepEqual(errors,[])
      return
    }
    if(process.argv.includes('--classification')){
      await route('/app/bank/questions/new')
      await wait('!!document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`)')
      assert.deepEqual(await js('[...document.querySelectorAll(`[aria-label="Phân loại câu 1"] [role="combobox"]`)].map(n=>n.getAttribute("aria-label"))'),['Trình độ câu 1','Chủ đề câu 1','Dạng câu 1','Độ khó câu 1'])
      await fill('textarea[aria-label="Câu 1 văn bản 1"]','Nội dung được giữ nguyên')
      await fill('textarea[aria-label="Câu 1 lựa chọn 1 văn bản 1"]','A')
      await fill('textarea[aria-label="Câu 1 lựa chọn 2 văn bản 1"]','B')
      await mouseClick('input[aria-label="Câu 1 đáp án đúng 2"]')
      await chooseEditor('Trình độ câu 1','N5')
      assert.equal(await js('document.querySelector(`[aria-label="Dạng câu 1"]`).disabled'),true)
      assert.equal(await js('document.querySelector(`[data-slot="bank-editor-header"]`).textContent.includes("Thêm câu hỏi")'),true)
      await chooseEditor('Chủ đề câu 1','Ngữ pháp')
      async function choices(){
        await mouseClick('[aria-label="Dạng câu 1"]')
        await wait('!!document.querySelector(`[role="listbox"]`)')
        const result=await js('[...document.querySelectorAll(`[role="option"]`)].filter(n=>n.getAttribute("aria-disabled")!=="true").map(n=>n.textContent.trim())')
        await key('Escape','Escape',27);await wait('!document.querySelector(`[role="listbox"]`)');return result
      }
      assert.deepEqual(await choices(),['Chọn mẫu ngữ pháp','Sắp xếp câu, chọn mảnh tại ★','Ngữ pháp trong văn bản'])
      await chooseEditor('Dạng câu 1','Chọn mẫu ngữ pháp','Đổi dạng và xóa nội dung')
      await chooseEditor('Chủ đề câu 1','Từ vựng')
      assert.equal(await js('document.querySelector(`[aria-label="Trình độ câu 1"]`).textContent.trim()'),'N5')
      await button('Lưu nháp')
      await wait('document.querySelector(`[role="alert"]`)?.textContent.includes("hãy chọn dạng câu")')
      assert.equal(Number(server.sql('SELECT count(*) FROM question_groups;')),0)
      assert.deepEqual(await choices(),['Đọc kanji','Chọn cách viết','Chọn từ theo ngữ cảnh','Chọn cách diễn đạt tương đương'])
      await chooseEditor('Trình độ câu 1','N2')
      assert.ok((await choices()).includes('Cấu tạo từ'))
      await chooseEditor('Dạng câu 1','Cấu tạo từ')
      await chooseEditor('Trình độ câu 1','N5')
      assert.equal((await choices()).includes('Cấu tạo từ'),false)
      await chooseEditor('Dạng câu 1','Đọc kanji')
      assert.equal(await js('document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`).value'),'')
      await fill('textarea[aria-label="Câu 1 văn bản 1"]','Nội dung mới sau đổi dạng')
      await mouseClick('input[aria-label="Câu 1 đáp án đúng 2"]')
      assert.equal(await js('document.querySelector(`input[aria-label="Câu 1 đáp án đúng 2"]`).checked'),true)
      await button('Lưu nháp')
      await wait('new RegExp("bank/groups/[0-9]+$").test(location.hash)&&document.body.textContent.includes("Đã lưu câu hỏi")')
      const id=Number(await js('location.hash.split("/").pop()'))
      const saved=await js(`window.desktop.getBankGroup({group_id:${id}})`)
      assert.equal(saved.ok,true);assert.equal(saved.data.group.questions[0].question_type,'kanji_reading');assert.equal(saved.data.group.questions[0].jlpt_level,'N5');assert.equal(saved.data.group.questions[0].correct_option_position,2)
      await window.reload()
      await wait('document.querySelector(`[aria-label="Dạng câu 1"]`)?.textContent.trim()==="Đọc kanji"')
      await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
      fs.writeFileSync(path.join(__dirname,'../out/bank-classification-cascade.png'),(await window.webContents.capturePage()).toPNG())
      const grammar=Number(server.sql("SELECT id FROM topics WHERE name='Ngữ pháp';"))
      const q={...saved.data.group.questions[0],topic_id:grammar};delete q.id
      const legacy=await js(`window.desktop.createBankGroup({group:${JSON.stringify({instructions:{blocks:[]},transcript:null,difficulty:null,is_active:false,stimuli:[],questions:[q]})}})`)
      assert.equal(legacy.ok,true)
      await route(`/app/bank/groups/${legacy.data.group_id}`)
      await wait('document.querySelector(`[aria-label="Dạng câu 1"]`)?.textContent.includes("Dạng cũ không phù hợp")')
      const before=server.count('BANK_UPDATE_GROUP')
      await button('Lưu nháp');await wait('document.querySelector(`[role="alert"]`)?.textContent.includes("không thuộc chủ đề")')
      assert.equal(server.count('BANK_UPDATE_GROUP'),before)
      await chooseEditor('Chủ đề câu 1','Từ vựng')
      await button('Lưu nháp')
      await wait(`document.body.textContent.includes('Đã lưu câu hỏi #${legacy.data.group_id}.')`)
      await route('/app/bank/groups/new')
      await wait('!!document.querySelector(`[aria-label="Trình độ câu 1"]`)')
      await chooseEditor('Trình độ câu 1','N5');await chooseEditor('Chủ đề câu 1','Ngữ pháp')
      await button('Thêm câu hỏi')
      await wait('document.querySelector(`[data-slot="question-author"]`)?.textContent.includes("Chọn chủ đề")')
      await chooseEditor('Trình độ câu 1','N2')
      await button('Câu 1');await wait('document.querySelector(`[aria-label="Trình độ câu 1"]`)?.textContent.trim()==="N2"')
      await button('Câu 2');await button('Lên')
      await wait('document.querySelector(`[aria-label="Trình độ câu 1"]`)?.textContent.trim()==="N2"')
      await button('Câu 2');await button('Xóa câu');await button('Đồng ý')
      await wait('document.querySelector(`[aria-label="Trình độ câu 1"]`)?.textContent.trim()==="N2"')
      assert.deepEqual(errors,[])
      console.log('Classification cascade: README labels, level/topic intersection, no fallback, pending save blocked, content/correct answer retained, save/F5, old mismatch blocked, pending level follows switch/reorder/delete OK')
      return
    }
    if(process.argv.includes('--authoring')){
      await require('./bank-authoring.cjs')({js,wait,button,route,fill,chooseEditor,mouseClick,window,server,topic,root})
      assert.deepEqual(errors,[])
      return
    }
    await route('/app/bank')
    await wait('!![...document.querySelectorAll("a")].find(node=>node.textContent.trim()==="Thêm câu hỏi")')
    assert.equal(await js('[...document.querySelectorAll("a")].some(node=>["Thêm câu đơn","Thêm nhóm câu hỏi"].includes(node.textContent.trim()))'),false)
    await js('[...document.querySelectorAll("a")].find(node=>node.textContent.trim()==="Thêm câu hỏi").click()')
    await wait('location.hash==="#/app/bank/questions/new"')
    await wait('!!document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`)')
    assert.equal(await js('document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`).closest("details")'),null)
    assert.equal(await js('!![...document.querySelectorAll("button")].find(node=>node.textContent.trim()==="Thêm câu hỏi" || node.textContent.trim()==="Xóa câu")'),false)
    assert.equal(await js('document.querySelector(`[data-slot="bank-instructions"]`).open'),false)
    await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve(true))))')
    fs.writeFileSync(path.join(__dirname,'../out/bank-single-form.png'),(await window.webContents.capturePage()).toPNG())
    await chooseEditor('Chủ đề câu 1','Từ vựng')
    await fill('textarea[aria-label="Câu 1 văn bản 1"]','日本語の問題')
    await fill('textarea[aria-label="Câu 1 lựa chọn 1 văn bản 1"]','正しい')
    await fill('textarea[aria-label="Câu 1 lựa chọn 2 văn bản 1"]','違う')
    await button('Lưu và sử dụng')
    await wait('new RegExp("bank/groups/[0-9]+$").test(location.hash) && document.body.textContent.includes("Đã lưu câu hỏi")')
    const oldId=Number(await js('location.hash.split("/").pop()'))
    assert.equal(await js(`!![...document.querySelectorAll('[data-sonner-toast][data-type="success"]')].find(node=>node.textContent.includes('Đã lưu câu hỏi #${oldId}.'))`),true)
    assert.equal(await js('[...document.querySelectorAll("p[role=status]")].some(node=>node.textContent.startsWith("Đã lưu"))'),false)
    await window.reload()
    await wait('!!document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`)')
    assert.equal(await js('document.querySelectorAll("[data-sonner-toast]").length'),0)
    assert.equal(await js('document.body.textContent.includes("Đã lưu câu hỏi")'),false)
    const exam=(await network.sendRequest('CREATE_ROOM',{config:{exam_format:'custom',selection_mode:'total',topic_id:topic,jlpt_level:null,duration_seconds:300,difficulty_quotas:{'1':1,'2':0,'3':0,'4':0,'5':0}}})).room
    await network.sendRequest('START_ROOM',{exam_id:exam.exam_id})
    const snapshot=server.sql(`SELECT payload_json FROM exam_groups WHERE exam_id=${exam.exam_id};`)
    await wait('!!document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`)')
    await fill('textarea[aria-label="Câu 1 văn bản 1"]','新しい問題')
    await button('Lưu câu hỏi')
    await wait(`location.hash!=="#/app/bank/groups/${oldId}" && !!new RegExp("bank/groups/[0-9]+$").test(location.hash)`)
    await wait('document.body.textContent.includes("Đã tạo phiên bản câu hỏi")')
    assert.equal(await js('!![...document.querySelectorAll(`[data-sonner-toast][data-type="success"]`)].find(node=>node.textContent.includes("Đã tạo phiên bản câu hỏi"))'),true)
    const newId=Number(await js('location.hash.split("/").pop()'))
    assert.notEqual(newId,oldId)
    assert.equal(server.sql(`SELECT payload_json FROM exam_groups WHERE exam_id=${exam.exam_id};`),snapshot)
    assert.equal(server.sql(`SELECT is_active FROM question_groups WHERE id=${oldId};`),'0')
    await wait('!!document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`)')
    await button('Xem trước nội dung')
    await wait('document.querySelector(`[role=dialog]`)?.textContent.includes("新しい問題")')
    await js('document.querySelector(`[data-slot=dialog-close]`).click()')
    await wait('!document.querySelector(`[role=dialog]`)')
    // Real file picker change in the sandboxed renderer; Main receives bytes only, never a path.
    await route('/app/bank/assets')
    await wait('!!document.querySelector(`input[type=file]`)')
    assert.equal(await js('document.body.textContent.includes("Mỗi lần tải lên tạo một phiên bản mới để giữ nguyên nội dung các bài thi cũ.")'),false)
    assert.equal(await js('!![...document.querySelectorAll("button")].find(n=>n.textContent.trim()==="Tải tệp lên")'),true)
    await js(`window.bankUrls=new Set();const make=URL.createObjectURL.bind(URL),drop=URL.revokeObjectURL.bind(URL);URL.createObjectURL=blob=>{const url=make(blob);bankUrls.add(url);return url};URL.revokeObjectURL=url=>{bankUrls.delete(url);drop(url)};void 0`)
    const png=fs.readFileSync(path.join(root,'server/sql/demo-assets/library-hours-v1.png')).toString('base64')
    await js(`(()=>{const input=document.querySelector('input[type=file]'),transfer=new DataTransfer();transfer.items.add(new File([Uint8Array.from(atob(${JSON.stringify(png)}),c=>c.charCodeAt(0))],'test.png',{type:'image/png'}));input.files=transfer.files;input.dispatchEvent(new Event('change',{bubbles:true}))})()`)
    await wait('document.body.textContent.includes("Đã tải tệp lên")')
    await wait('document.querySelectorAll("article").length===1')
    const mediaRowHeight=await js('document.querySelector("article").getBoundingClientRect().height')
    await button('Xem tệp')
    await wait('document.querySelector(`[data-slot="bank-media-preview"] img[alt="Xem trước media"]`)?.naturalWidth>0')
    assert.equal(await js('bankUrls.size'),1)
    assert.equal(await js('!!document.querySelector("article img, article audio")'),false)
    assert.equal(await js('document.querySelector("article").getBoundingClientRect().height'),mediaRowHeight)
    await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
    assert.equal(await js('(()=>{const r=document.querySelector(`[data-slot="bank-media-preview"]`).getBoundingClientRect();return Math.abs(r.left+r.width/2-innerWidth/2)<3&&Math.abs(r.top+r.height/2-innerHeight/2)<3})()'),true)
    if(process.argv.includes('--media-ui'))fs.writeFileSync(path.join(__dirname,'../out/bank-media-modal-image.png'),(await window.webContents.capturePage()).toPNG())
    await js('document.querySelector(`[data-slot="bank-media-preview"] [data-slot="dialog-close"]`).click()')
    await wait('!document.querySelector(`[data-slot="bank-media-preview"]`) && bankUrls.size===0 && document.activeElement.textContent.trim()==="Xem tệp"')
    const wav=fs.readFileSync(path.join(root,'server/sql/demo-assets/quick-response-v1.wav')).toString('base64')
    await js(`(()=>{const input=document.querySelector('input[type=file]'),transfer=new DataTransfer();transfer.items.add(new File([Uint8Array.from(atob(${JSON.stringify(wav)}),c=>c.charCodeAt(0))],'test.wav',{type:'audio/wav'}));input.files=transfer.files;input.dispatchEvent(new Event('change',{bubbles:true}))})()`)
    await wait('document.querySelectorAll("article").length===2')
    await js('(()=>{const row=[...document.querySelectorAll("article")].find(n=>n.querySelector("h3").textContent.startsWith("Âm thanh"));[...row.querySelectorAll("button")].find(n=>n.textContent.trim()==="Xem tệp").click()})()')
    await wait('document.querySelector(`[data-slot="bank-media-preview"] audio`)?.readyState>=1')
    assert.equal(await js('document.querySelector(`[data-slot="bank-media-preview"]`).textContent.includes("Nghe âm thanh")'),true)
    if(process.argv.includes('--media-ui'))fs.writeFileSync(path.join(__dirname,'../out/bank-media-modal-audio.png'),(await window.webContents.capturePage()).toPNG())
    await key('Escape','Escape',27)
    await wait('!document.querySelector(`[data-slot="bank-media-preview"]`) && bankUrls.size===0')
    const asset=server.sql("SELECT id FROM assets WHERE kind='image';")
    await route(`/app/bank/groups/${newId}`)
    await wait('bankUrls.size===0 && !!document.querySelector(`[data-slot="bank-instructions"]`)')
    await mouseClick('[data-slot="bank-instructions"] > summary')
    const fixtureDetail=await js(`window.desktop.getBankGroup({group_id:${newId}})`)
    const fixtureInput=load('renderer/features/bank/model/editor.ts').prepareGroupEdit(fixtureDetail.data.group)
    fixtureInput.instructions={blocks:[{type:'image',asset_version_id:asset}]}
    const preparedMedia=await js(`window.desktop.updateBankGroup({group_id:${newId},group:${JSON.stringify(fixtureInput)}})`)
    assert.equal(preparedMedia.ok,true,JSON.stringify(preparedMedia))
    // Reload the editor data without losing the page's Blob URL instrumentation.
    await route('/app/bank/assets');await wait('!!document.querySelector(`input[type="file"]`)')
    await route(`/app/bank/groups/${newId}`);await wait('!!document.querySelector(`[data-slot="bank-instructions"]`)')
    await mouseClick('[data-slot="bank-instructions"] > summary')
    await mouseClick('[data-slot="bank-instructions"] [data-slot="legacy-content-edit"] > summary')
    await button('Chọn ảnh')
    await wait('document.querySelector(`[role=dialog]`)?.textContent.includes("Chọn media") && !![...document.querySelectorAll("button")].find(node=>node.textContent.trim()==="Chọn tệp" && !node.disabled)')
    await button('Chọn tệp')
    await wait('!document.querySelector(`[role=dialog]`)')
    await button('Lưu câu hỏi')
    await wait(`document.body.textContent.includes('Đã lưu câu hỏi #${newId}.')`)
    const detail=await js(`window.desktop.getBankGroup({group_id:${newId}})`)
    assert.equal(detail.ok,true);assert.equal(detail.data.group.assets[0].id,asset)
    if(process.argv.includes('--media-ui')){
      await route('/app/bank/assets')
      await wait('document.querySelectorAll("article").length===2 && ![...document.querySelectorAll("button")].find(n=>n.textContent.trim()==="Tải lại media").disabled')
      assert.equal(await js('bankUrls.size'),0)
      assert.equal(await js('document.querySelector("input[type=file]").tabIndex'),-1)
      assert.equal(await js('getComputedStyle(document.querySelector(`[data-slot="bank-media-list"]`)).gridTemplateColumns.split(" ").length'),2)
      await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
      fs.writeFileSync(path.join(__dirname,'../out/bank-media-desktop.png'),(await window.webContents.capturePage()).toPNG())
      window.setSize(900,850)
      await wait('window.innerWidth<1000')
      await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
      assert.equal(await js('document.documentElement.scrollWidth<=window.innerWidth'),true)
      assert.equal(await js('getComputedStyle(document.querySelector(`[data-slot="bank-media-list"]`)).gridTemplateColumns.split(" ").length'),1)
      fs.writeFileSync(path.join(__dirname,'../out/bank-media-narrow.png'),(await window.webContents.capturePage()).toPNG())
      await js(`(()=>{const input=document.querySelector('input[type=file]'),transfer=new DataTransfer();transfer.items.add(new File([],'empty.png',{type:'image/png'}));input.files=transfer.files;input.dispatchEvent(new Event('change',{bubbles:true}))})()`)
      await wait('document.querySelector(`[role="alert"]`)?.textContent.includes("Tệp đang trống")')
      assert.equal(Number(server.sql('SELECT count(*) FROM assets;')),2)
      assert.deepEqual(errors,[])
      console.log('Media UI: compact responsive rows, Vietnamese upload button, removed technical description, success toast, PNG/WAV upload and real decode in centered modal, unchanged row height, close/Escape/focus and URL cleanup, picker/save and empty-file validation OK')
      return
    }

    assert.equal(await js('!!document.querySelector(`[data-slot="bank-editor-mode"]`)'),false)
    assert.equal(await js('document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`).value'),'新しい問題')
    assert.equal(await js(`document.querySelector('[aria-label="Hướng dẫn"]').textContent.includes(${JSON.stringify(asset)})`),true)
    // A saved response from an editor that was left must never navigate back to that editor.
    let releaseSave,saveWaiting=false,saveFinished=false
    const send=network.sendRequest.bind(network), gate=new Promise(resolve=>{releaseSave=resolve})
    network.sendRequest=async(action,payload)=>{
      if(action==='BANK_UPDATE_GROUP'){saveWaiting=true;await gate}
      const data=await send(action,payload)
      if(action==='BANK_UPDATE_GROUP')saveFinished=true
      return data
    }
    await wait('!!document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`)')
    await fill('textarea[aria-label="Câu 1 văn bản 1"]','Lưu rồi rời trang')
    await button('Lưu câu hỏi')
    await waitFor(()=>saveWaiting,'Pending group save')
    await route('/app/bank/assets')
    await wait('!!document.querySelector(`input[type="file"]`)')
    releaseSave()
    await waitFor(()=>saveFinished,'Committed background save')
    await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve(true))))')
    assert.equal(await js('location.hash'),'#/app/bank/assets')
    network.sendRequest=send
    // The full group form still creates multiple questions and shared material via the same API.
    await route('/app/bank')
    await wait('!![...document.querySelectorAll("a")].find(node=>node.textContent.trim()==="Thêm câu hỏi")')
    await route('/app/bank/groups/new') // Legacy group URL remains editable; the list exposes one creation action.
    await wait('location.hash==="#/app/bank/groups/new" && !!document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`)')
    await chooseEditor('Chủ đề câu 1','Từ vựng')
    assert.equal(await js('!![...document.querySelectorAll("button")].find(node=>node.textContent.trim()==="Thêm câu hỏi")'),true)
    await button('Thêm ngữ liệu')
    await fill('textarea[aria-label="Ngữ liệu 1 văn bản 1"]','Đoạn đọc dùng chung')
    await button('Thêm câu hỏi')
    for(let q=1;q<=2;q++){
      await button(`Câu ${q}`)
      await fill(`textarea[aria-label="Câu ${q} văn bản 1"]`,`Câu hỏi ${q}`)
      await fill(`textarea[aria-label="Câu ${q} lựa chọn 1 văn bản 1"]`,'A')
      await fill(`textarea[aria-label="Câu ${q} lựa chọn 2 văn bản 1"]`,'B')
    }
    await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve(true))))')
    fs.writeFileSync(path.join(__dirname,'../out/bank-group-form.png'),(await window.webContents.capturePage()).toPNG())
    assert.equal(await js('!![...document.querySelectorAll("button")].find(node=>node.textContent.trim()==="Dùng form câu đơn")'),false)
    await button('Lưu nháp')
    await wait('new RegExp("bank/groups/[0-9]+$").test(location.hash) && document.body.textContent.includes("Đã lưu nhóm")')
    assert.equal(await js('!![...document.querySelectorAll(`[data-sonner-toast][data-type="success"]`)].find(node=>node.textContent.includes("Đã lưu nhóm"))'),true)
    assert.equal(await js('[...document.querySelectorAll("p[role=status]")].some(node=>node.textContent.startsWith("Đã lưu"))'),false)
    const multiId=Number(await js('location.hash.split("/").pop()'))
    const multi=await js(`window.desktop.getBankGroup({group_id:${multiId}})`)
    assert.equal(multi.data.group.questions.length,2)
    assert.equal(multi.data.group.stimuli[0].content.blocks[0].text,'Đoạn đọc dùng chung')
    await route('/app/bank')
    await wait(`document.body.textContent.includes('Nhóm #${multiId}') && document.body.textContent.includes('Câu đơn #${newId}')`)
    // A one-question text_grammar aggregate is still a catalog group, including after F5/save.
    const catalogGroup=await js(`window.desktop.createBankGroup({group:{instructions:{blocks:[]},transcript:null,difficulty:1,is_active:false,
      stimuli:[{position:1,label:'本文',content:{blocks:[{type:'text',text:'文章'},{type:'blank',id:'gap1'}]}}],
      questions:[{position:1,topic_id:${Number(server.sql("SELECT id FROM topics WHERE name='Ngữ pháp';"))},difficulty:1,jlpt_level:'N5',question_type:'text_grammar',prompt:{blocks:[{type:'text',text:'適切な言葉'}]},target_ref_id:'gap1',correct_option_position:1,is_active:true,
        options:[1,2,3,4].map(position=>({position,presentation:'content',content:{blocks:[{type:'text',text:String(position)}]}}))}]}})`)
    assert.equal(catalogGroup.ok,true)
    const singletonId=catalogGroup.data.group_id
    await button('Tải lại kho')
    await wait(`!![...document.querySelectorAll('article')].find(node=>node.querySelector('h3')?.textContent==='Nhóm #${singletonId}' && node.textContent.includes('1 câu'))`)
    assert.equal(await js(`document.body.textContent.includes('Câu đơn #${singletonId}')`),false)
    await js(`[...document.querySelectorAll('article')].find(node=>node.querySelector('h3')?.textContent==='Nhóm #${singletonId}').querySelector('a').click()`)
    await wait(`location.hash==='#/app/bank/groups/${singletonId}' && document.body.textContent.includes('Nhóm câu hỏi #${singletonId}') && !!document.querySelector('[role="combobox"][aria-label="Dạng câu 1"]')`)
    assert.equal(await js('!![...document.querySelectorAll("button")].find(node=>node.textContent.trim()==="Dùng form câu đơn")'),false)
    assert.equal(await js('!![...document.querySelectorAll("button")].find(node=>node.textContent.trim()==="Thêm câu hỏi")'),true)
    await window.reload()
    await wait(`document.body.textContent.includes('Nhóm câu hỏi #${singletonId}') && !!document.querySelector('[role="combobox"][aria-label="Dạng câu 1"]')`)
    await button('Lưu nháp')
    await wait(`document.body.textContent.includes('Đã lưu nhóm #${singletonId}.')`)
    await route('/app/bank/questions/new')
    await wait('!!document.querySelector(`[role="combobox"][aria-label="Dạng câu 1"]`) && !!document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`)')
    await fill('textarea[aria-label="Câu 1 văn bản 1"]','Giữ nội dung khi đổi dạng')
    await chooseEditor('Trình độ câu 1','N5')
    await chooseEditor('Chủ đề câu 1','Ngữ pháp')
    await chooseEditor('Dạng câu 1','Ngữ pháp trong văn bản','Đổi dạng và xóa nội dung')
    await wait('document.body.textContent.includes("Thêm nhóm câu hỏi") && !![...document.querySelectorAll("button")].find(node=>node.textContent.trim()==="Thêm câu hỏi")')
    assert.equal(await js('document.querySelector(`textarea[aria-label="Câu 1 văn bản 1"]`).value'),'')
    assert.equal(await js('!![...document.querySelectorAll("button")].find(node=>node.textContent.trim()==="Dùng form câu đơn")'),false)
    await route('/app/bank')
    await wait(`document.body.textContent.includes('Nhóm #${singletonId}')`)
    // A single question's group metadata must never replace its own difficulty in the list.
    server.sql(`UPDATE question_groups SET difficulty=5 WHERE id=${newId};`)
    // Create enough real drafts via trusted IPC to exercise the list's server pagination.
    await js(`(async()=>{for(let i=0;i<13;i++){const result=await window.desktop.createBankGroup({group:{instructions:{blocks:[]},transcript:null,difficulty:null,is_active:false,stimuli:[],questions:[]}});if(!result.ok)throw new Error(result.error.code)}})()`)
    await button('Tải lại kho')
    await wait('document.querySelectorAll("article").length===12')
    const listFilters=[],sendFilters=network.sendRequest.bind(network)
    let delayedList=null,detailReads=0,typeReads=0
    const delayList=kind=>{let release;const promise=new Promise(resolve=>{release=resolve});delayedList={kind,promise};return release}
    network.sendRequest=async(action,payload)=>{
      if(action==='BANK_LIST_GROUPS')listFilters.push(structuredClone(payload))
      if(action==='BANK_GET_GROUP')detailReads++
      if(action==='BANK_GET_TYPE_CATALOG')typeReads++
      const gate=action==='BANK_LIST_GROUPS'&&delayedList?.kind===payload.entry_kind?delayedList:null
      if(gate)delayedList=null
      const result=await sendFilters(action,payload)
      if(gate)await gate.promise
      return result
    }
    assert.equal(await js('document.querySelector(`[data-slot="bank-filters"]`).querySelectorAll(`[role="combobox"]`).length'),7)
    assert.equal(await js('[...document.querySelector(`[data-slot="bank-filters"]`).querySelectorAll("select")].filter(node=>node.getClientRects().length>0).length'),0)
    const first=await js('document.querySelector(`article h3`).textContent')
    await button('Tiếp')
    await wait(`document.querySelector('article h3')?.textContent!==${JSON.stringify(first)}`)
    await mouseClick('[role="combobox"][aria-label="Lọc loại nội dung"]')
    await wait('document.querySelectorAll(`[role="listbox"] [role="option"]`).length===3')
    await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve(true))))')
    fs.writeFileSync(path.join(__dirname,'../out/bank-kind-dropdown.png'),(await window.webContents.capturePage()).toPNG())
    await key('Escape','Escape',27)
    await wait('!document.querySelector(`[role="listbox"]`)')
    await wait('document.activeElement?.getAttribute("aria-label")==="Lọc loại nội dung"')
    await key('ArrowDown','ArrowDown',40)
    await wait('!!document.querySelector(`[role="listbox"]`)')
    await wait('document.activeElement?.getAttribute("role")==="option"')
    await key('Home','Home',36)
    await key('ArrowDown','ArrowDown',40)
    await wait('document.activeElement?.getAttribute("role")==="option" && document.activeElement.textContent.trim()==="Câu đơn"')
    const releaseSingle=delayList('single'),detailsBeforeSingle=detailReads
    await key('Enter','Enter',13)
    await wait('!document.querySelector(`[role="listbox"]`) && document.querySelector(`[aria-label="Lọc loại nội dung"]`).textContent.includes("Câu đơn")')
    await wait('!!document.querySelector(`[role="status"][aria-label="Đang tải danh sách câu hỏi"]`)')
    assert.equal(await js('document.querySelectorAll("article").length'),0)
    assert.equal(await js('document.body.textContent.includes("Đang tải dữ liệu")'),false)
    assert.equal(await js('!!document.querySelector(`[aria-label="Phân trang ngân hàng"]`)'),false)
    assert.equal(await js('document.querySelector(`[aria-label="Lọc dạng câu"]`).textContent.trim()'),'Mọi dạng câu')
    releaseSingle()
    await wait('document.querySelectorAll("article").length===2 && [...document.querySelectorAll("article h3")].every(node=>node.textContent.startsWith("Câu đơn #"))')
    assert.equal(await js(`(()=>{const row=[...document.querySelectorAll('article')].find(node=>node.querySelector('h3').textContent==='Câu đơn #${newId}');return row.textContent.includes('Độ khó 1')&&!row.textContent.includes('Độ khó 5')})()`),true)
    await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
    fs.writeFileSync(path.join(__dirname,'../out/bank-single-difficulty.png'),(await window.webContents.capturePage()).toPNG())
    assert.equal(detailReads,detailsBeforeSingle)
    assert.equal(await js('document.querySelector(`[aria-label="Phân trang ngân hàng"] [aria-current="page"]`).textContent'),'1')
    assert.equal(await js('[...document.querySelectorAll("button")].find(node=>node.textContent.trim()==="Tiếp").disabled'),true)
    assert.equal(await js('!!document.querySelector(`[aria-label="Lọc độ khó câu"]`) && !document.querySelector(`[aria-label="Lọc độ khó nhóm"]`)'),true)
    // Change kind again while an older real TLS response is held in Main.
    const releaseGroup=delayList('group'),detailsBeforeGroup=detailReads
    await chooseKind('group')
    await wait('!!document.querySelector(`[role="status"][aria-label="Đang tải danh sách câu hỏi"]`) && !document.querySelector("article")')
    await chooseKind('single',false)
    await bankSettled()
    assert.equal(await js('[...document.querySelectorAll("article h3")].every(node=>node.textContent.startsWith("Câu đơn #"))'),true)
    releaseGroup()
    // The renderer must ignore that old group completion, including its loading flag.
    await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
    assert.equal(await js('document.querySelectorAll("article").length===2 && [...document.querySelectorAll("article h3")].every(node=>node.textContent.startsWith("Câu đơn #"))'),true)
    assert.equal(detailReads,detailsBeforeGroup)
    await chooseKind('group')
    await wait('document.querySelectorAll("article").length===12 && [...document.querySelectorAll("article h3")].every(node=>node.textContent.startsWith("Nhóm #"))')
    assert.equal(await js('!document.querySelector(`[aria-label="Lọc độ khó câu"]`) && !!document.querySelector(`[aria-label="Lọc độ khó nhóm"]`)'),true)
    server.sql(`UPDATE question_groups SET difficulty=4 WHERE id=${singletonId};`)
    await button('Tiếp')
    await wait(`!![...document.querySelectorAll('article h3')].find(node=>node.textContent==='Nhóm #${singletonId}')`)
    assert.equal(await js(`(()=>{const row=[...document.querySelectorAll('article')].find(node=>node.querySelector('h3').textContent==='Nhóm #${singletonId}');return row.textContent.includes('1 câu · Độ khó 4')&&!row.textContent.includes('Độ khó 1')})()`),true)
    server.sql(`UPDATE question_groups SET difficulty=1 WHERE id=${singletonId};`)
    assert.equal(detailReads,detailsBeforeGroup)
    assert.equal(await js('!![...document.querySelectorAll("article h3")].find(node=>node.textContent.startsWith("Câu đơn #"))'),false)
    await chooseKind('single')
    await wait('document.querySelectorAll("article").length===2')
    await chooseFilter('Lọc trạng thái','Đang tắt / nháp')
    await wait('document.querySelectorAll("article").length===1')
    await chooseKind('group')
    await wait('document.querySelectorAll("article").length===12')
    await chooseFilter('Lọc trạng thái','Tất cả trạng thái')
    await chooseKind('all')
    await bankSettled()
    assert.equal(await js('document.querySelector(`[data-slot="bank-filters"]`).querySelectorAll(`[role="combobox"]`).length'),7)
    await chooseFilter('Lọc độ khó nhóm','2')
    await chooseFilter('Lọc độ khó câu','1')
    await bankSettled()
    await wait('document.querySelectorAll("article").length===0')
    await chooseKind('single');await bankSettled()
    await wait('document.querySelectorAll("article").length===2')
    assert.equal(listFilters.at(-1).question_difficulty,1)
    assert.equal(Object.hasOwn(listFilters.at(-1),'group_difficulty'),false)
    assert.equal(await js('!!document.querySelector(`[aria-label="Lọc độ khó câu"]`) && !document.querySelector(`[aria-label="Lọc độ khó nhóm"]`)'),true)
    await chooseKind('group');await bankSettled()
    await wait('document.querySelectorAll("article").length===12')
    assert.equal(Object.hasOwn(listFilters.at(-1),'question_difficulty'),false)
    assert.equal(Object.hasOwn(listFilters.at(-1),'group_difficulty'),false)
    assert.equal(await js('document.querySelector(`[aria-label="Lọc độ khó nhóm"]`).textContent.includes("Mọi độ khó nhóm")'),true)
    await chooseKind('all')
    await chooseFilter('Lọc chủ đề','Từ vựng');await bankSettled()
    await wait('document.querySelectorAll("article").length===3')
    await chooseFilter('Lọc chủ đề','Ngữ pháp');await bankSettled()
    await wait('document.querySelectorAll("article").length===1')
    await chooseFilter('Lọc trình độ','N5')
    await chooseFilter('Lọc dạng câu','Ngữ pháp trong văn bản')
    await chooseFilter('Lọc độ khó nhóm','1')
    await chooseFilter('Lọc độ khó câu','1');await bankSettled()
    await wait(`document.querySelectorAll('article').length===1 && document.body.textContent.includes('Nhóm #${singletonId}')`)
    assert.equal(listFilters.at(-1).topic_id,Number(server.sql("SELECT id FROM topics WHERE name='Ngữ pháp';")))
    assert.equal(listFilters.at(-1).jlpt_level,'N5')
    assert.equal(listFilters.at(-1).question_type,'text_grammar')
    assert.equal(listFilters.at(-1).group_difficulty,1)
    await chooseKind('single');await bankSettled()
    await wait('document.querySelectorAll("article").length===0')
    assert.equal(Object.hasOwn(listFilters.at(-1),'group_difficulty'),false)
    await chooseFilter('Lọc dạng câu','Chưa gắn dạng')
    await chooseFilter('Lọc trình độ','Chưa gắn trình độ');await bankSettled()
    await chooseFilter('Lọc chủ đề','Từ vựng');await bankSettled()
    await wait('document.querySelectorAll("article").length===2')
    assert.equal(listFilters.at(-1).question_type,null);assert.equal(listFilters.at(-1).jlpt_level,null)
    await chooseFilter('Lọc độ khó câu','Mọi độ khó câu')
    await chooseFilter('Lọc trình độ','Mọi trình độ')
    await chooseFilter('Lọc dạng câu','Mọi dạng câu')
    await chooseFilter('Lọc chủ đề','Tất cả chủ đề')
    await chooseKind('all')
    await chooseFilter('Lọc trạng thái','Đang bật')
    assert.equal(typeReads,0,'Filter/page changes must reuse the current page catalog')
    network.sendRequest=sendFilters
    await wait('document.querySelectorAll("article").length===1')
    await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve(true))))')
    fs.writeFileSync(path.join(__dirname,'../out/bank-admin-ui.png'),(await window.webContents.capturePage()).toPNG())
    window.setSize(900,850)
    await wait('window.innerWidth<1000')
    assert.ok(await js('document.documentElement.scrollWidth<=window.innerWidth'))
    await window.reload()
    await wait('document.querySelectorAll("article").length===12')
    foreign=new BrowserWindow(options)
    const probe=path.join(directory,'foreign.html');fs.writeFileSync(probe,'<!doctype html><title>Foreign</title>')
    await foreign.loadFile(probe)
    assert.match(await foreign.webContents.executeJavaScript('window.desktop.listBankGroups({}).then(()=>"unexpected",error=>error.message)'),/Invalid IPC sender/)
    foreign.destroy();foreign=null
    server.sql(`UPDATE users SET role='user' WHERE id=${user.id};`)
    await button('Tải lại kho')
    await wait('location.hash==="#/app" && !document.querySelector(`a[aria-label="Quản lý kho"]`)')
    assert.equal(await js('typeof window.require'), 'undefined')
    assert.equal(await js('typeof window.desktop.sendRequest'),'undefined')
    assert.deepEqual(errors,[])
    console.log('All seven shadcn filter menus via trusted mouse/keyboard; kind-dependent difficulty visibility/request cleanup; server entry_kind filtering with page reset/has_more/composed filters; catalog singleton groups after F5/save/type change; single/group forms, rich preservation, no conversion controls; admin UI → real Preload/IPC/Main → C TLS/DB/raw files: role guard, read-only topics, rich group edit, snapshot/version, PNG upload/hash/preview/URL cleanup, picker, pagination/filter/F5, foreign sender and demotion OK')
  } catch(error) {
    console.error('Bank UI failed:',error,'console:',errors)
    fs.writeFileSync(path.join(__dirname,'../out/bank-ui-failure.png'),(await window.webContents.capturePage()).toPNG())
    fs.writeFileSync(path.join(__dirname,'../out/bank-ui-failure.txt'),await js('document.body.textContent'))
    throw error
  } finally {
    foreign?.destroy();window.destroy();cleanup();bank.dispose();auth.dispose();await sessions.dispose();connection.dispose();network.dispose();await server.stop()
  }
}
app.once('quit',()=>{if(directory.startsWith(path.join(os.tmpdir(),'nihonquiz-bank-ui-'))){try{fs.rmSync(directory,{recursive:true,force:true})}catch{}}})
app.whenReady().then(run).then(()=>app.quit(),error=>{console.error(error);app.exit(1)})
