const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path')
module.exports=async({js,wait,button,route,fill,chooseEditor,mouseClick,window,server,root})=>{
  const types=(await js('window.desktop.getBankTypeCatalog({})')).data.items
  const names={listening_quick:'Phản hồi nhanh',listening_task:'Hiểu nhiệm vụ',listening_points:'Nắm điểm chính',listening_outline:'Hiểu khái quát',listening_utterance:'Chọn lời nói theo tình huống',listening_integrated:'Hiểu tổng hợp'}
  const prompt='textarea[aria-label="Câu 1 văn bản 1"]',assets={}
  const settled=()=>wait('!!document.querySelector(`#bank-edit`) && !document.querySelector(`#bank-edit`).disabled && !document.querySelector(`[data-slot="bank-editor-header"]`).textContent.includes("Có thay đổi chưa lưu")')
  const read=async id=>((await js(`window.desktop.getBankQuestion({question_id:${id}})`)).data.entry)
  const save=async label=>{await button(label);await wait('new RegExp("bank/questions/[0-9]+$").test(location.hash)');await settled();return Number(await js('location.hash.split("/").pop()'))}
  for(const [kind,file,media_type] of [['audio','quick-response-v1.wav','audio/wav'],['image','library-hours-v1.png','image/png']]){
    const base64=fs.readFileSync(path.join(root,'server/sql/demo-assets',file)).toString('base64')
    const result=await js(`window.desktop.uploadBankAsset({kind:${JSON.stringify(kind)},media_type:${JSON.stringify(media_type)},bytes:Uint8Array.from(atob(${JSON.stringify(base64)}),c=>c.charCodeAt(0))})`)
    assert.equal(result.ok,true,JSON.stringify(result));assets[kind]=result.data.id
  }
  async function pick(label,asset){
    await button(label);await wait('!!document.querySelector(`[role="dialog"] article`)')
    await js(`(()=>{const row=[...document.querySelectorAll('[role="dialog"] article')].find(n=>n.textContent.includes(${JSON.stringify(asset)}));if(!row)throw new Error('Missing asset');[...row.querySelectorAll('button')].find(n=>n.textContent.trim()==='Chọn tệp').setAttribute('data-listening-asset','true')})()`)
    await mouseClick('[data-listening-asset="true"]');await wait('!document.querySelector(`[role="dialog"]`)')
  }
  let last
  for(const code of Object.keys(names).filter(code=>code!=='listening_integrated')){
    const type=types.find(t=>t.code===code)
    await route('/app/bank/questions/new')
    await wait('!!document.querySelector(`[aria-label="Trình độ câu 1"]`)')
    await chooseEditor('Trình độ câu 1',type.levels[0]);await chooseEditor('Chủ đề câu 1','Nghe hiểu');await chooseEditor('Dạng câu 1',names[code])
    assert.equal(await js('document.querySelector(`[data-slot="bank-editor-header"]`).textContent.includes("Thêm câu nghe")'),true)
    assert.equal(await js('!!document.querySelector(`[aria-label="Độ khó nhóm"], [data-slot="shared-materials"], [aria-label="Danh sách câu trong nhóm"]`)'),false)
    assert.equal(await js('[...document.querySelectorAll("button")].some(b=>b.textContent.trim()==="Thêm câu hỏi")'),false)
    assert.equal(await js('document.querySelectorAll(`[data-slot="question-author"] input[type="radio"]`).length'),type.option_count)
    await fill(prompt,'Câu nghe '+code)
    if(!['listening_quick','listening_outline','listening_utterance'].includes(code))for(let i=1;i<=type.option_count;i++)await fill(`textarea[aria-label="Câu 1 lựa chọn ${i} văn bản 1"]`,'答え'+i)
    await chooseEditor('Độ khó câu 1','Mức 3')
    await mouseClick(`input[aria-label="Câu 1 đáp án đúng ${type.option_count}"]`)
    if(code==='listening_quick'){
      await save('Lưu nháp')
      const writes=server.count('BANK_UPDATE_QUESTION')
      await button('Lưu và sử dụng');await wait('!!document.querySelector(`#q-0-prompt-error`) && document.activeElement?.id==="q-0-prompt"')
      assert.equal(server.count('BANK_UPDATE_QUESTION'),writes)
    }
    await pick('Thêm âm thanh cho câu',assets.audio)
    if(code==='listening_utterance'){
      await button('Lưu và sử dụng');await wait('document.querySelector(`#q-0-prompt-error`)?.textContent.includes("ảnh")')
      await pick('Thêm tranh tình huống',assets.image)
    }
    const id=await save('Lưu và sử dụng'),saved=await read(id)
    assert.equal(Object.hasOwn(saved,'questions'),false);assert.equal(saved.stimuli.length,0)
    assert.equal(saved.difficulty,3);assert.equal(saved.question.difficulty,3);assert.equal(saved.is_active,true)
    assert.equal(saved.question.question_type,code);assert.equal(saved.question.correct_option_position,type.option_count)
    assert.ok(saved.question.prompt.blocks.some(n=>n.type==='audio'&&n.asset_version_id===assets.audio))
    if(code==='listening_utterance')assert.ok(saved.question.prompt.blocks.some(n=>n.type==='image'&&n.asset_version_id===assets.image))
    await window.reload();await settled()
    assert.equal(await js('!!document.querySelector(`[aria-label="Độ khó nhóm"], [data-slot="shared-materials"], [aria-label="Danh sách câu trong nhóm"]`)'),false)
    assert.equal(await js(`document.querySelector('input[aria-label="Câu 1 đáp án đúng ${type.option_count}"]').checked`),true)
    last={id,saved}
  }
  await chooseEditor('Độ khó câu 1','Mức 4');await save('Lưu và sử dụng')
  assert.equal((await read(last.id)).difficulty,4);assert.equal((await read(last.id)).question.difficulty,4)
  await js('document.querySelector(`#q-0-prompt`).scrollIntoView({block:"center"});void 0')
  fs.writeFileSync(path.join(__dirname,'../out/bank-listening-question.png'),(await window.webContents.capturePage()).toPNG())
  console.log('Individual listening: 5 independent types, both creation routes, per-question media/answers/difficulty, no shared/add controls, missing audio/image focus, draft/use/F5 OK')

  // Ngữ liệu âm thanh của câu cũ được giữ nguyên khi lưu lại.
  const old={instructions:last.saved.instructions,transcript:'PRIVATE',difficulty:5,is_active:false,stimuli:[{position:1,label:'Shared legacy audio',content:{blocks:[{type:'audio',asset_version_id:assets.audio}]}}],question:{...last.saved.question,is_active:false,prompt:{blocks:[{type:'text',text:'Keep legacy question'}]},difficulty:2}}
  const created=await js(`window.desktop.createBankQuestion({entry:${JSON.stringify((old))}})`);assert.equal(created.ok,true,JSON.stringify(created))
  await route(`/app/bank/questions/${created.data.question_id}`);await settled()
  assert.equal(await js('!!document.querySelector(`[data-slot="single-attached-materials"]`)'),true)
  await save('Lưu nháp')
  let legacy=await read(created.data.question_id)
  assert.deepEqual(legacy.stimuli,old.stimuli);assert.equal(legacy.difficulty,2);assert.equal(legacy.question.difficulty,2)
  assert.equal(Object.hasOwn(legacy,'questions'),false)
}
