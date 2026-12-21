const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path')
module.exports=async({js,wait,button,route,fill,chooseEditor,mouseClick,window,server})=>{
  const material=i=>`textarea[aria-label="Ngữ liệu ${i} văn bản 1"]`
  const answer=(q,i)=>`textarea[aria-label="Câu ${q} lựa chọn ${i} văn bản 1"]`
  const settled=()=>wait('!!document.querySelector(`[data-slot="text-save-actions"]`) && !document.querySelector(`fieldset`).disabled && !document.querySelector(`[data-slot="bank-editor-header"]`).textContent.includes("Có thay đổi chưa lưu")')
  const read=async id=>(await js(`window.desktop.getBankGroup({group_id:${id}})`)).data.group
  const save=async label=>{await button(label);await wait('new RegExp("bank/groups/[0-9]+$").test(location.hash)');await settled();return Number(await js('location.hash.split("/").pop()'))}
  const screenshot=async name=>{await js('document.querySelector(`[data-slot="bank-editor-header"]`).scrollIntoView();void 0');await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))');fs.writeFileSync(path.join(__dirname,`../out/${name}.png`),(await window.webContents.capturePage()).toPNG())}
  const blank=async()=>{
    await js(`(()=>{const n=document.querySelector(${JSON.stringify(material(1))});n.focus();n.setSelectionRange(n.value.length,n.value.length);[...n.parentElement.querySelectorAll('button')].find(b=>b.textContent.trim()==='Chèn ô trống').click()})()`)
  }
  await route('/app/bank/groups/new')
  await wait('!!document.querySelector(`[aria-label="Trình độ câu 1"]`)')
  await chooseEditor('Trình độ câu 1','N5');await chooseEditor('Chủ đề câu 1','Ngữ pháp');await chooseEditor('Dạng câu 1','Ngữ pháp trong văn bản')
  await chooseEditor('Độ khó nhóm','Mức 2')
  await button('Thêm đoạn đọc');await fill(material(1),'今日は日本語を勉強します。')
  await blank();await wait('document.querySelector(`[aria-label="Ô trống của câu 1"]`)?.textContent.includes("Ô trống 1")')
  for(let i=1;i<=4;i++)await fill(answer(1,i),'一'+i)
  await mouseClick('input[aria-label="Câu 1 đáp án đúng 2"]')
  await fill(material(1),(await js(`document.querySelector(${JSON.stringify(material(1))}).value`))+'そして')
  await blank();await wait('!!document.querySelector(`[aria-label="Ô trống của câu 2"]`)')
  assert.equal(await js('document.querySelectorAll(`[aria-label^="Trình độ câu"]`).length'),1)
  assert.equal(await js('document.querySelectorAll(`[aria-label^="Chủ đề câu"]`).length'),1)
  assert.equal(await js('document.querySelector(`[aria-label="Ô trống của câu 2"]`).textContent.includes("Ô trống 2")'),true)
  // Drafts remain savable; publish focuses the actual missing choice and sends no write.
  const id=await save('Lưu nháp')
  await button('Câu 2')
  const writes=server.count('BANK_UPDATE_GROUP')
  await button('Lưu và sử dụng')
  await wait('!!document.querySelector(`#q-1-option-0-error`) && document.activeElement?.id==="q-1-option-0"')
  assert.equal(server.count('BANK_UPDATE_GROUP'),writes)
  for(let i=1;i<=4;i++)await fill(answer(2,i),'二'+i)
  await mouseClick('input[aria-label="Câu 2 đáp án đúng 4"]')
  await save('Lưu và sử dụng')
  let saved=await read(id)
  const gaps=saved.stimuli[0].content.blocks.filter(n=>n.type==='blank')
  assert.equal(gaps.length,2);assert.equal(saved.questions.length,2);assert.equal(saved.is_active,true)
  assert.deepEqual(saved.questions.map(q=>q.target_ref_id),gaps.map(n=>n.id))
  assert.deepEqual(saved.questions.map(q=>q.correct_option_position),[2,4])
  await window.reload();await settled();await button('Ô trống 2')
  await wait(`document.querySelector(${JSON.stringify(answer(2,4))})?.value==="二4"`)
  assert.equal(await js('document.querySelector(`input[aria-label="Câu 2 đáp án đúng 4"]`).checked'),true)
  assert.equal(await js('[...document.querySelectorAll("button")].some(b=>/Định dạng|cách đọc|furigana/i.test(b.textContent))'),false)
  assert.equal(await js('document.querySelectorAll(`select,aside#bank-preview`).length'),0)
  await screenshot('bank-group-cloze')
  // Deleting a token clears the corresponding link only; answers survive draft/F5.
  const oldText=await js(`document.querySelector(${JSON.stringify(material(1))}).value`)
  await fill(material(1),oldText.replace('（　）',''))
  await save('Lưu nháp');saved=await read(id)
  assert.equal(saved.questions[0].target_ref_id,null);assert.equal(saved.questions[1].target_ref_id,gaps[1].id)
  assert.equal(saved.questions[0].options[0].content.blocks[0].text,'一1')
  await button('Lưu và sử dụng')
  await wait('document.activeElement?.id==="q-0-target"')
  console.log('Minimal cloze: auto-create/link/select, one classification, draft/use/F5, missing answer focus, removal retains questions/answers OK')

  await route('/app/bank/groups/new');await wait('!!document.querySelector(`[aria-label="Trình độ câu 1"]`)')
  await chooseEditor('Trình độ câu 1','N1');await chooseEditor('Chủ đề câu 1','Đọc hiểu');await chooseEditor('Dạng câu 1','Tổng hợp nhiều văn bản')
  await button('Lưu và sử dụng');await wait('!!document.querySelector(`#shared-error`)')
  for(let i=1;i<=2;i++){await button('Thêm đoạn đọc');await fill(material(i),`文書${i}。`+'長い文章です。'.repeat(35))}
  for(let q=1;q<=2;q++){
    if(q===2)await button('Thêm câu hỏi')
    await fill(`textarea[aria-label="Câu ${q} văn bản 1"]`,`文書${q}について、正しいものはどれですか。`)
    for(let i=1;i<=4;i++)await fill(answer(q,i),`答え${q}-${i}`)
    await chooseEditor(`Độ khó câu ${q}`,`Mức ${q+1}`)
  }
  await chooseEditor('Độ khó nhóm','Mức 3')
  assert.equal(await js('document.querySelectorAll(`[aria-label^="Dạng câu"]`).length'),1)
  const readingId=await save('Lưu và sử dụng'),reading=await read(readingId)
  assert.equal(reading.stimuli.length,2);assert.deepEqual(reading.questions.map(q=>q.difficulty),[2,3])
  assert.ok(reading.questions.every(q=>q.jlpt_level==='N1'&&q.question_type==='reading_integrated'&&q.is_active))
  await window.reload();await settled();await screenshot('bank-group-reading')
  assert.equal(await js('document.querySelectorAll(`aside#bank-preview`).length'),0)
  window.setSize(820,900);await js('new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))')
  assert.equal(await js('document.documentElement.scrollWidth<=innerWidth'),true)
  await screenshot('bank-group-reading-narrow')
  console.log('Minimal reading: A/B shared material, common metadata, question-specific difficulty, use/F5 and narrow full-width layout OK')

  // Legacy mixed classifications stay per-question and are never unified on draft save.
  const topics=(await js('window.desktop.listBankTopics({})')).data.items
  const topic=topics.find(t=>t.name==='Đọc hiểu').id
  const mixed={instructions:{blocks:[]},transcript:null,difficulty:3,is_active:false,stimuli:reading.stimuli,questions:reading.questions.map((q,i)=>{
    const next={...q,topic_id:topic,jlpt_level:'N1',question_type:i?'reading_short':'reading_medium',is_active:false};delete next.id;return next
  })}
  const created=await js(`window.desktop.createBankGroup({group:${JSON.stringify(mixed)}})`)
  assert.equal(created.ok,true,JSON.stringify(created))
  await route(`/app/bank/groups/${created.data.group_id}`);await settled()
  await button('Câu 2');await wait('!!document.querySelector(`[aria-label="Dạng câu 2"]`)')
  assert.equal(await js('document.querySelector(`[aria-label="Dạng câu 2"]`).textContent.trim()'),'Đoạn ngắn')
  await save('Lưu nháp')
  assert.deepEqual((await read(created.data.group_id)).questions.map(q=>q.question_type),['reading_medium','reading_short'])

  // A new common group changes templates as a whole only after explicit confirmation.
  await route('/app/bank/groups/new');await wait('!!document.querySelector(`[aria-label="Trình độ câu 1"]`)')
  await chooseEditor('Trình độ câu 1','N5');await chooseEditor('Chủ đề câu 1','Đọc hiểu');await chooseEditor('Dạng câu 1','Đoạn vừa')
  await button('Thêm đoạn đọc');await fill(material(1),'Keep shared content')
  await button('Thêm câu hỏi');await fill(answer(2,1),'Keep second answer')
  const chooseType=async decision=>{
    await mouseClick('[aria-label="Dạng câu 1"]');await wait('!!document.querySelector(`[role="listbox"]`)')
    await js(`(()=>{[...document.querySelectorAll('[role="option"]')].find(n=>n.textContent.trim()==='Tra cứu thông tin').setAttribute('data-group-reset','true')})()`)
    await mouseClick('[data-group-reset="true"]');await wait('!!document.querySelector(`[role="alertdialog"]`)')
    assert.equal(await js('document.querySelector(`[role="alertdialog"]`).textContent.includes("Đổi dạng của nhóm?")'),true)
    await button(decision);await wait('!document.querySelector(`[role="alertdialog"]`)')
  }
  const resetWrites=server.count('BANK_CREATE_GROUP')
  await chooseType('Ở lại')
  assert.equal(await js(`document.querySelector(${JSON.stringify(material(1))}).value`),'Keep shared content')
  await chooseType('Đổi dạng và xóa nội dung')
  assert.equal(await js('document.querySelectorAll(`[aria-label="Danh sách câu trong nhóm"] [aria-pressed]`).length'),1)
  assert.equal(await js(`!!document.querySelector(${JSON.stringify(material(1))})`),false)
  assert.equal(await js(`document.querySelector(${JSON.stringify(answer(1,1))}).value`),'')
  assert.equal(server.count('BANK_CREATE_GROUP'),resetWrites)
  console.log('Group metadata: legacy mixed types preserved; new common group reset cancel/accept scopes and no implicit write OK')
}
