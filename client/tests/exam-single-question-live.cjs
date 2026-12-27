const assert = require('node:assert/strict')

// Chạy trong fixture Electron/TLS của rooms.integration.cjs với kho mẫu đầy đủ.
module.exports = async ({ window, js, wait, waitFor, route, button, network, auth, exam, peer, rooms, server }) => {
  const unwrap = result => { assert.equal(result.ok, true, JSON.stringify(result)); return result.data }
  const submit = async () => {
    // Event của tài khoản khác có thể đang làm mới bài; chỉ bấm sau khi UI sẵn sàng.
    await wait('Array.from(document.querySelectorAll("button")).some(b=>b.textContent.trim()==="Nộp bài" && !b.disabled)')
    await button('Nộp bài')
    await wait('Array.from(document.querySelectorAll("[role=dialog] button")).some(b=>b.textContent.trim()==="Xác nhận nộp bài" && !b.disabled)')
    await button('Xác nhận nộp bài')
  }
  const config = { exam_format: 'custom', selection_mode: 'by_type', jlpt_level: 'N3', topic_id: null,
    duration_seconds: 3600, type_quotas: [
      { question_type: 'reading_information', difficulty: null, quantity: 2 },
      { question_type: 'listening_quick', difficulty: null, quantity: 1 },
    ] }
  const user = auth.getAuthState().user.id
  const started = unwrap(await exam.sendTimedExamRequest('START_PRACTICE', { config })).exam
  const id = started.exam_id
  assert.equal(started.question_count, 3)
  const page = unwrap(await exam.sendExamRequest('GET_EXAM_SECTION', { exam_id: id, section_position: 1, after_position: 0, limit: 100 }))
  assert.equal(page.items.length, 3)
  assert.ok(page.items.every(q => !('correct_option_position' in q) && !('questions' in q)))
  const key = position => Number(server.sql(`SELECT correct_option_position FROM attempt_questions WHERE exam_id=${id} AND user_id=${user} AND position=${position};`))
  const first = key(1)
  const second = key(2)
  await route(`/app/practice/${id}/exam`)
  await wait('!!document.getElementById("answer-1-1")')
  assert.equal(await js('!!document.querySelector(`[aria-label="Câu hỏi cùng ngữ liệu"]`)'), false)
  await wait('!!document.querySelector(`[data-slot="question-stimuli"] img`)?.complete')
  await js(`document.getElementById('answer-1-${first}').click()`)
  await button('Lưu đáp án')
  await wait('document.querySelector(`[role="progressbar"]`)?.getAttribute("aria-valuenow")==="1"')
  await button('Câu tiếp')
  await wait('!!document.getElementById("answer-2-1")')
  await js(`document.getElementById('answer-2-${second === 1 ? 2 : 1}').click()`)
  await button('Lưu đáp án')
  await wait('document.querySelector(`[role="progressbar"]`)?.getAttribute("aria-valuenow")==="2"')

  network.disconnectTransport()
  await waitFor(() => auth.getAuthState().status === 'authenticated' && network.state === 'connected', 'resume practice session')
  await wait('!!document.getElementById("answer-1-1") || !!document.getElementById("answer-2-1")')
  await new Promise(resolve => { window.webContents.once('did-finish-load', resolve); window.webContents.reload() })
  await wait(`document.getElementById('answer-1-${first}')?.dataset.state==='checked'`)
  assert.equal(await js('document.querySelector(`[role="progressbar"]`).getAttribute("aria-valuenow")'), '2')
  await js('document.querySelector(`button[aria-label^="Câu 3,"]`).click()')
  await wait('!!document.querySelector("audio")?.src.startsWith("blob:")')
  assert.equal(await js('(async()=>{const a=document.querySelector("audio");a.muted=true;await a.play();const ok=!a.paused;a.pause();return ok})()'), true)
  await submit()
  await wait(`location.hash==='#/app/practice/${id}/result'`)
  const result = (await network.sendRequest('GET_EXAM', { exam_id: id })).exam.result
  assert.equal(result.correct_count, 1)
  assert.equal(result.question_count, 3)
  await route(`/app/practice/${id}/review`)
  await wait('!!document.querySelector(`[data-slot="practice-review-question"]`)')
  assert.equal(await js('document.querySelector(`[data-slot="practice-review-question"]`).textContent.includes("Bạn đã chọn")'), true)
  assert.equal(await js('document.querySelector(`[data-slot="practice-review-question"]`).textContent.includes("Đáp án đúng")'), true)
  console.log('PASS live standalone practice: image/audio, save, reconnect, F5, score 1/3 and review')

  const roomConfig = { ...config, type_quotas: [{ question_type: 'reading_short', difficulty: null, quantity: 2 }] }
  const room = unwrap(await rooms.sendRoomRequest('CREATE_ROOM', { config: roomConfig })).room
  await peer.sendRequest('JOIN_ROOM', { room_code: room.room_code })
  unwrap(await rooms.sendRoomRequest('START_ROOM', { exam_id: room.exam_id }))
  const own = unwrap(await exam.sendExamRequest('GET_EXAM_SECTION', { exam_id: room.exam_id, section_position: 1, after_position: 0 }))
  const other = await peer.sendRequest('GET_EXAM_SECTION', { exam_id: room.exam_id, section_position: 1, after_position: 0 })
  assert.equal(own.items.length, 2)
  assert.equal(other.items.length, 2)
  const ownerKey = Number(server.sql(`SELECT correct_option_position FROM attempt_questions WHERE exam_id=${room.exam_id} AND user_id=${user} AND position=1;`))
  await route(`/app/rooms/${room.exam_id}/exam`)
  await wait('!!document.getElementById("answer-1-1")')
  await js(`document.getElementById('answer-1-${ownerKey}').click()`)
  await button('Lưu đáp án')
  await wait('document.querySelector(`[role="progressbar"]`)?.getAttribute("aria-valuenow")==="1"')
  const peerAnswers = await peer.sendRequest('GET_EXAM_ANSWERS', { exam_id: room.exam_id, answers_revision: 0, after_position: 0 })
  assert.deepEqual(peerAnswers.items, [])
  await peer.sendRequest('UPDATE_ANSWER', { exam_id: room.exam_id, position: 1, selected_option_position: other.items[0].options[0].position })
  await peer.sendRequest('SUBMIT_EXAM', { exam_id: room.exam_id })
  await submit()
  await wait(`location.hash==='#/app/rooms/${room.exam_id}/result'`)
  unwrap(await rooms.sendRoomRequest('CLOSE_ROOM', { exam_id: room.exam_id }))
  const ownerResult = (await network.sendRequest('GET_EXAM', { exam_id: room.exam_id })).exam.result
  assert.equal(ownerResult.correct_count, 1)
  assert.equal(ownerResult.question_count, 2)
  await route(`/app/rooms/${room.exam_id}/review`)
  await wait('!!document.querySelector(`[data-slot="practice-review-question"]`)')
  await route('/app/history')
  await wait('document.querySelectorAll("tbody tr").length>=2 && !!document.querySelector("canvas")?.width')
  const history = await network.sendRequest('GET_HISTORY', {})
  assert.equal(history.items.find(r => r.exam_id === id).correct_count, 1)
  assert.equal(history.items.find(r => r.exam_id === room.exam_id).correct_count, 1)
  assert.ok(history.items.every(r => r.user_id === user))
  console.log('PASS live standalone room: two accounts, isolated answers/results, room review and history chart')
}
