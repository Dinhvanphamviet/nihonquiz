const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path')
module.exports=async({js,wait,button,route,fill,chooseEditor,mouseClick,window,server,root})=>{
  const passage='textarea[aria-label="Đoạn đọc văn bản 1"]',prompt='textarea[aria-label="Câu 1 văn bản 1"]'
  const settled=()=>wait('!!document.querySelector(`#bank-edit`) && !document.querySelector(`#bank-edit`).disabled && !document.querySelector(`[data-slot="bank-editor-header"]`).textContent.includes("Có thay đổi chưa lưu")')
  const read=async id=>(await js(`window.desktop.getBankGroup({group_id:${id}})`)).data.group
  const save=async label=>{await button(label);await wait('new RegExp("bank/groups/[0-9]+$").test(location.hash)');await settled();return Number(await js('location.hash.split("/").pop()'))}
  await route('/app/bank/questions/new');await wait('!!document.querySelector(`[aria-label="Trình độ câu 1"]`)')
  await chooseEditor('Trình độ câu 1','N3');await chooseEditor('Chủ đề câu 1','Đọc hiểu');await chooseEditor('Dạng câu 1','Đoạn ngắn')
  await wait(`!!document.querySelector(${JSON.stringify(passage)})`)
  assert.equal(await js('document.querySelectorAll(`[aria-label^="Phân loại câu"] [role="combobox"]`).length'),4)
  assert.equal(await js('document.querySelectorAll(`#shared`).length'),1)
  assert.equal(await js('!!document.querySelector(`[data-slot="shared-materials"], [aria-label="Độ khó nhóm"], [aria-label="Danh sách câu trong nhóm"]`)'),false)
  assert.equal(await js('document.body.textContent.includes("Đoạn đọc dùng chung")'),false)
  assert.equal(await js('[...document.querySelectorAll("button")].some(b=>["Thêm đoạn đọc","Thêm ảnh tài liệu chung","Thêm câu hỏi cho bài đọc"].includes(b.textContent.trim()))'),false)
  assert.equal(await js(`(()=>{const metadata=document.querySelector('[aria-label="Phân loại câu 1"]'),p=document.querySelector(${JSON.stringify(passage)}),q=document.querySelector(${JSON.stringify(prompt)}),choices=document.querySelector('#q-0-options');return !!(metadata.compareDocumentPosition(p)&Node.DOCUMENT_POSITION_FOLLOWING)&&!!(p.compareDocumentPosition(q)&Node.DOCUMENT_POSITION_FOLLOWING)&&!!(q.compareDocumentPosition(choices)&Node.DOCUMENT_POSITION_FOLLOWING)})()`),true)
  for(const selector of ['[data-slot="short-reading-passage"]','#q-0-prompt','#q-0-option-0']){
    assert.equal(await js(`(()=>{const section=document.querySelector(${JSON.stringify(selector)}),text=section.querySelector('textarea'),image=section.querySelector('[data-slot="media-attachments"]');return !!text&&!!image&&!!(text.compareDocumentPosition(image)&Node.DOCUMENT_POSITION_FOLLOWING)})()`),true)
  }
  await fill(prompt,'図書館は何時からですか。')
  for(let i=1;i<=4;i++)await fill(`textarea[aria-label="Câu 1 lựa chọn ${i} văn bản 1"]`,'選択肢'+i)
  await mouseClick('input[aria-label="Câu 1 đáp án đúng 3"]')
  const writes=server.count('BANK_CREATE_GROUP')
  await button('Lưu và sử dụng');await wait('!!document.querySelector(`#shared-error`) && document.activeElement?.id==="shared"')
  assert.equal(server.count('BANK_CREATE_GROUP'),writes)
  await fill(passage,'図書館は午前九時から午後五時までです。')
  const base64=fs.readFileSync(path.join(root,'server/sql/demo-assets/library-hours-v1.png')).toString('base64')
  const image=await js(`window.desktop.uploadBankAsset({kind:'image',media_type:'image/png',bytes:Uint8Array.from(atob(${JSON.stringify(base64)}),c=>c.charCodeAt(0))})`)
  assert.equal(image.ok,true,JSON.stringify(image))
  async function pick(selector){
    await mouseClick(selector);await wait('!!document.querySelector(`[role="dialog"] article`)')
    await js(`(()=>{const row=[...document.querySelectorAll('[role="dialog"] article')].find(n=>n.textContent.includes(${JSON.stringify(image.data.id)}));[...row.querySelectorAll('button')].find(n=>n.textContent.trim()==='Chọn tệp').setAttribute('data-reading-image','true')})()`)
    await mouseClick('[data-reading-image="true"]');await wait('!document.querySelector(`[role="dialog"]`)')
  }
  await pick('[data-slot="short-reading-passage"] [data-slot="media-attachments"] button')
  await pick('#q-0-option-0 [data-slot="media-attachments"] button')
  await fill(passage,'図書館は午前八時から午後五時までです。')
  await fill('textarea[aria-label="Câu 1 lựa chọn 1 văn bản 1"]','午前八時')
  await chooseEditor('Độ khó câu 1','Mức 2')
  const id=await save('Lưu và sử dụng'),saved=await read(id)
  assert.equal(saved.questions.length,1);assert.equal(saved.stimuli.length,1)
  assert.equal(saved.questions[0].correct_option_position,3);assert.equal(saved.difficulty,2)
  assert.equal(saved.stimuli[0].content.blocks.find(n=>n.type==='text').text,'図書館は午前八時から午後五時までです。')
  assert.equal(saved.stimuli[0].content.blocks.find(n=>n.type==='image').asset_version_id,image.data.id)
  assert.equal(saved.questions[0].options[0].content.blocks.find(n=>n.type==='image').asset_version_id,image.data.id)
  await window.reload();await settled()
  assert.equal(await js(`document.querySelector(${JSON.stringify(passage)}).value`),'図書館は午前八時から午後五時までです。')
  assert.equal(await js('!!document.querySelector(`[data-slot="shared-materials"]`)'),false)
  await js('document.querySelector(`[data-slot="bank-editor-header"]`).scrollIntoView();void 0')
  fs.writeFileSync(path.join(__dirname,'../out/bank-short-reading-text.png'),(await window.webContents.capturePage()).toPNG())
  console.log('Short reading: classification first, direct passage/question/choices, no shared controls, text before optional image, validation focus and image/text save/F5 OK')

  // Group reading also starts with text and keeps its existing text/table/image payload.
  await chooseEditor('Dạng câu 1','Tra cứu thông tin')
  assert.equal(await js('!!document.querySelector(`[aria-label="Độ khó nhóm"]`)'),true)
  assert.equal(await js('!!(document.querySelector(`[aria-label="Phân loại câu 1"]`).compareDocumentPosition(document.querySelector(`[data-slot="shared-materials"]`))&Node.DOCUMENT_POSITION_FOLLOWING)'),true)
  const material='[data-slot="shared-materials"]'
  assert.equal(await js(`(()=>{const section=document.querySelector(${JSON.stringify(material)}),buttons=[...section.querySelectorAll('button')];return buttons.findIndex(b=>b.textContent.trim()==='Thêm đoạn đọc')<buttons.findIndex(b=>b.textContent.trim()==='Thêm ảnh tài liệu chung')})()`),true)
  assert.equal(await js('!!(document.querySelector(`textarea[aria-label="Ngữ liệu 1 văn bản 1"]`).compareDocumentPosition(document.querySelector(`[aria-label="Ngữ liệu 1 · Ảnh tài liệu"]`))&Node.DOCUMENT_POSITION_FOLLOWING)'),true)
  await save('Lưu nháp')
  assert.deepEqual((await read(id)).stimuli,saved.stimuli)

  const legacy={instructions:saved.instructions,transcript:null,difficulty:5,is_active:false,stimuli:[{...saved.stimuli[0],label:'Keep label'},{position:2,label:'Legacy second passage',content:{blocks:[{type:'marked_text',id:'reading-word',text:'図書館',underline:true},{type:'ruby',base:'日本',reading:'にほん'}]}}],questions:saved.questions.map(({id,...q})=>({...q,is_active:false,target_ref_id:'reading-word'}))}
  const created=await js(`window.desktop.createBankGroup({group:${JSON.stringify(legacy)}})`);assert.equal(created.ok,true,JSON.stringify(created))
  await route(`/app/bank/groups/${created.data.group_id}`);await settled()
  assert.equal(await js('!!document.querySelector(`[data-slot="shared-materials"]`)'),false)
  assert.equal(await js('document.querySelectorAll(`[data-slot="short-reading-passage"] textarea`).length'),2)
  await save('Lưu nháp')
  const roundtrip=await read(created.data.group_id)
  assert.deepEqual(roundtrip.stimuli,legacy.stimuli);assert.equal(roundtrip.questions[0].target_ref_id,'reading-word')
  assert.equal(roundtrip.questions[0].correct_option_position,3);assert.equal(roundtrip.difficulty,5)
  window.setSize(820,900);await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
  assert.equal(await js('document.documentElement.scrollWidth<=innerWidth'),true)
  console.log('Reading groups and legacy short reading: text-first order, extra passages/media/labels/IDs/ruby/target/answers/difficulty retained; narrow layout OK')
}
