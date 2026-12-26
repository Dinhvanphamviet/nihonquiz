const assert = require('node:assert/strict')

module.exports = async ({ js, wait, button, route, fill, chooseEditor, mouseClick, window, server }) => {
  const prompt = 'textarea[aria-label="Câu 1 văn bản 1"]'
  const answer = i => `textarea[aria-label="Câu 1 lựa chọn ${i} văn bản 1"]`
  const material = i => `textarea[aria-label="Ngữ liệu ${i} văn bản 1"]`
  const settled = () => wait('!!document.querySelector(`[data-slot="text-save-actions"]`) && !document.querySelector(`#bank-edit`).disabled && !document.querySelector(`[data-slot="bank-editor-header"]`).textContent.includes("Có thay đổi chưa lưu")')
  const read = async id => (await js(`window.desktop.getBankQuestion({question_id:${id}})`)).data.entry
  const save = async label => {
    await button(label)
    await wait('new RegExp("bank/questions/[0-9]+$").test(location.hash)')
    await settled()
    return Number(await js('location.hash.split("/").pop()'))
  }
  const noGroupControls = async () => {
    assert.equal(await js('!!document.querySelector(`[aria-label="Độ khó nhóm"], [aria-label="Danh sách câu trong nhóm"]`)'), false)
    assert.equal(await js('[...document.querySelectorAll("button")].some(n=>["Thêm câu hỏi","Thêm câu hỏi cho bài đọc","Xóa câu"].includes(n.textContent.trim()))'), false)
  }

  // Hai ngữ liệu A/B vẫn thuộc một câu, giữ đáp án và mức khó sau khi tải lại.
  await route('/app/bank/questions/new')
  await wait(`!!document.querySelector(${JSON.stringify(prompt)})`)
  await chooseEditor('Trình độ câu 1', 'N2')
  await chooseEditor('Chủ đề câu 1', 'Đọc hiểu')
  await chooseEditor('Dạng câu 1', 'Tổng hợp nhiều văn bản')
  await noGroupControls()
  for (let i = 1; i <= 2; i++) {
    await button('Thêm đoạn đọc')
    await fill(material(i), `文書${i}`)
  }
  await fill(prompt, 'AとBの共通点は何ですか。')
  for (let i = 1; i <= 4; i++) await fill(answer(i), `答え${i}`)
  await chooseEditor('Độ khó câu 1', 'Mức 3')
  await mouseClick('input[aria-label="Câu 1 đáp án đúng 3"]')
  const readingId = await save('Lưu và sử dụng')
  const reading = await read(readingId)
  assert.equal(Object.hasOwn(reading, 'questions'), false)
  assert.equal(reading.stimuli.length, 2)
  assert.equal(reading.question.correct_option_position, 3)
  assert.equal(reading.question.difficulty, 3)
  await window.reload()
  await settled()
  await noGroupControls()
  assert.deepEqual(await read(readingId), reading)

  // Ô trống chỉ liên kết với câu đang soạn, không tạo thêm câu khi chèn lần nữa.
  await route('/app/bank/questions/new')
  await wait(`!!document.querySelector(${JSON.stringify(prompt)})`)
  await chooseEditor('Trình độ câu 1', 'N5')
  await chooseEditor('Chủ đề câu 1', 'Ngữ pháp')
  await chooseEditor('Dạng câu 1', 'Ngữ pháp trong văn bản')
  await button('Thêm đoạn đọc')
  await fill(material(1), '今日は日本語を勉強します。')
  const blank = () => js(`(()=>{const n=document.querySelector(${JSON.stringify(material(1))});n.focus();n.setSelectionRange(n.value.length,n.value.length);[...n.parentElement.querySelectorAll('button')].find(b=>b.textContent.trim()==='Chèn ô trống').click()})()`)
  await blank()
  await wait('document.querySelector(`[aria-label="Ô trống của câu 1"]`)?.textContent.includes("Ô trống 1")')
  await blank()
  await noGroupControls()
  for (let i = 1; i <= 4; i++) await fill(answer(i), `一${i}`)
  await mouseClick('input[aria-label="Câu 1 đáp án đúng 2"]')
  const clozeId = await save('Lưu và sử dụng')
  const cloze = await read(clozeId)
  const gaps = cloze.stimuli[0].content.blocks.filter(n => n.type === 'blank')
  assert.equal(gaps.length, 1)
  assert.equal(cloze.question.target_ref_id, gaps[0].id)
  assert.equal(cloze.question.correct_option_position, 2)
  await window.reload()
  await settled()
  assert.deepEqual(await read(clozeId), cloze)
  assert.equal(server.sql(`SELECT count(*) FROM questions WHERE entry_id=${clozeId};`), '1')
  console.log('Standalone reading A/B and cloze, answers, references, no group controls and reload OK')
}
