const assert=require('node:assert/strict')
const fs=require('node:fs'),path=require('node:path')

module.exports=async({js,wait,button,route,fill,chooseEditor,mouseClick,window,server,topic})=>{
  const prompt='textarea[aria-label="Câu 1 văn bản 1"]'
  const answer=i=>`textarea[aria-label="Câu 1 lựa chọn ${i} văn bản 1"]`
  const settled=()=>wait('!!document.querySelector(`[data-slot="text-save-actions"] button`) && !document.querySelector(`[data-slot="text-save-actions"] button`).disabled')
  const read=async id=>(await js(`window.desktop.getBankGroup({group_id:${id}})`)).data.group
  await route('/app/bank/questions/new')
  await wait('!!document.querySelector(`[data-slot="simple-text-editor"]`)')
  await chooseEditor('Trình độ câu 1','N5');await chooseEditor('Chủ đề câu 1','Từ vựng');await chooseEditor('Dạng câu 1','Đọc kanji')
  assert.equal(await js('document.querySelectorAll(`[data-slot="simple-text-editor"] textarea`).length'),5)
  assert.equal(await js('!!document.querySelector(`[data-slot="text-editor-advanced"]`)'),false)
  assert.equal(await js('!!document.querySelector(`[aria-label="Bật câu đơn"]`)'),false)
  await fill(prompt,'学校へ行きます。')
  await js(`(()=>{const node=document.querySelector(${JSON.stringify(prompt)});node.focus();node.setSelectionRange(0,2)})()`)
  await button('Đánh dấu từ')
  await wait('document.querySelector(`[aria-label="Các phần đã đánh dấu"]`)?.textContent.includes("学校")')
  assert.equal(await js('!!document.querySelector(`[data-slot="text-editor-advanced"]`)'),false)
  assert.equal(await js(`document.querySelector(${JSON.stringify(prompt)}).value`),'学校へ行きます。')
  await fill(answer(1),'がっこう');await mouseClick('input[aria-label="Câu 1 đáp án đúng 2"]')
  await button('Lưu nháp')
  await wait('new RegExp("bank/groups/[0-9]+$").test(location.hash) && document.body.textContent.includes("Đã lưu câu hỏi")')
  const id=Number(await js('location.hash.split("/").pop()'))
  let saved=await read(id),q=saved.questions[0]
  assert.equal(saved.is_active,false);assert.equal(q.is_active,false);assert.equal(q.options.length,4)
  const mark=q.prompt.blocks.find(n=>n.type==='marked_text')
  assert.ok(mark?.id);assert.equal(q.target_ref_id,mark.id);assert.equal(q.correct_option_position,2)
  await window.reload();await wait('!!document.querySelector(`[aria-label="Các phần đã đánh dấu"]`)')
  // Publishing incomplete content gives inline feedback and does not issue an update.
  const writes=server.count('BANK_UPDATE_GROUP')
  await button('Lưu và sử dụng')
  await wait('!!document.querySelector(`#q-0-option-1-error`) && document.activeElement?.id==="q-0-option-1"')
  assert.equal(server.count('BANK_UPDATE_GROUP'),writes)
  for(let i=2;i<=4;i++)await fill(answer(i),['','', 'がこう','がっこ','がっこお'][i])
  await fill(prompt,'学校へ毎日行きます。')
  await button('Lưu và sử dụng');await settled()
  saved=await read(id);q=saved.questions[0]
  assert.equal(saved.is_active,true);assert.equal(q.is_active,true);assert.equal(q.target_ref_id,mark.id)
  assert.deepEqual(q.prompt.blocks.find(n=>n.type==='marked_text'),mark)
  await window.reload();await wait(`document.querySelector(${JSON.stringify(prompt)})?.value==="学校へ毎日行きます。"`)
  assert.equal(await js('document.querySelector(`input[aria-label="Câu 1 đáp án đúng 2"]`).checked'),true)
  await js('document.querySelector(`[data-slot="bank-editor-header"]`).scrollIntoView();void 0')
  await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
  fs.writeFileSync(path.join(__dirname,'../out/bank-simple-text.png'),(await window.webContents.capturePage()).toPNG())
  await chooseEditor('Chủ đề câu 1','Ngữ pháp');await chooseEditor('Dạng câu 1','Chọn mẫu ngữ pháp')
  await fill(prompt,'わたしは学生です。')
  await js(`(()=>{const node=document.querySelector(${JSON.stringify(prompt)});node.focus();node.setSelectionRange(4,4)})()`)
  await button('Chèn ô trống')
  assert.equal(await js(`document.querySelector(${JSON.stringify(prompt)}).value`),'わたしは（　）学生です。')
  assert.equal(await js('!!document.querySelector(`[data-slot="text-editor-advanced"]`)'),false)
  await button('Lưu nháp');await settled()
  q=(await read(id)).questions[0]
  const gap=q.prompt.blocks.find(n=>n.type==='blank');assert.ok(gap);assert.equal(q.target_ref_id,gap.id)
  assert.equal(await js('[...document.querySelectorAll("button")].some(n=>/Định dạng|cách đọc|furigana/i.test(n.textContent))'),false)
  await mouseClick('[aria-label="Bỏ ô trống 1"]')
  await button('Lưu nháp');await settled()
  q=(await read(id)).questions[0]
  assert.equal(q.target_ref_id,null);assert.equal(q.correct_option_position,2)
  assert.equal(q.options[1].content.blocks[0].text,'がこう')
  console.log('Guided text: compact defaults, mark/blank stay inline, draft/publish/F5, focus/no write on missing answer, reference preservation and minimal controls OK')

  // A legacy rich document must remain byte-for-byte equivalent when saved via the compact form.
  const doc=text=>({blocks:[{type:'text',text}]})
  const ruby={blocks:[{type:'ruby',base:'日本',reading:'にほん'}]}
  const rich={blocks:[{type:'table',children:[{type:'table_row',children:[{type:'table_cell',children:[{type:'text',text:'表'}]}]}]},{type:'paragraph',children:[{type:'marked_text',id:'legacy-word',text:'学校',underline:true}]}]}
  const legacy={instructions:doc('Keep instructions'),transcript:null,difficulty:null,is_active:false,stimuli:[],questions:[{position:1,topic_id:topic,difficulty:3,jlpt_level:'N5',question_type:'kanji_reading',prompt:rich,target_ref_id:'legacy-word',is_active:false,correct_option_position:4,options:[1,2,3,4,5].map(position=>({position,presentation:'content',content:position===1?ruby:doc('答'+position)}))}]}
  const created=await js(`window.desktop.createBankGroup({group:${JSON.stringify(legacy)}})`)
  assert.equal(created.ok,true,JSON.stringify(created))
  const legacyId=created.data.group_id
  await route(`/app/bank/groups/${legacyId}`);await settled()
  assert.equal(await js(`!!document.querySelector(${JSON.stringify(prompt)})`),false)
  assert.equal(await js('!!document.querySelector(`[data-slot="text-editor-advanced"]`)'),false)
  assert.equal(await js('document.querySelectorAll(`[data-slot="simple-text-editor"] input[type="radio"]`).length'),5)
  await fill(answer(1),'日本語')
  await button('Lưu nháp');await settled()
  const roundtrip=(await read(legacyId)).questions[0]
  assert.deepEqual(roundtrip.prompt,rich);assert.equal(roundtrip.target_ref_id,'legacy-word')
  assert.deepEqual(roundtrip.options[0].content,{blocks:[{type:'ruby',base:'日本',reading:'にほん'},{type:'text',text:'語'}]})
  assert.deepEqual(roundtrip.options[4],legacy.questions[0].options[4]);assert.equal(roundtrip.correct_option_position,4)
  await button('Dùng 4 phương án nhập chữ');await button('Hủy')
  assert.equal(await js('document.querySelectorAll(`[data-slot="simple-text-editor"] input[type="radio"]`).length'),5)
  await js('document.querySelector(`[data-slot="bank-editor-header"]`).scrollIntoView();void 0')
  await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
  fs.writeFileSync(path.join(__dirname,'../out/bank-simple-text-legacy.png'),(await window.webContents.capturePage()).toPNG())
  window.setSize(800,900)
  await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
  assert.equal(await js('document.documentElement.scrollWidth<=innerWidth'),true)
  assert.equal(await js('getComputedStyle(document.querySelector(`[data-slot="bank-editor-header"]`)).position'),'static')
  assert.equal(await js('!!document.querySelector(`aside#bank-preview`)'),false)
  console.log('Guided text legacy: table/paragraph/target preserved, ruby reading retained on typing, excess answer retained and destructive trim cancellable; narrow layout OK')
}
