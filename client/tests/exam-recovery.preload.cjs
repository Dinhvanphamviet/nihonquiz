// Cầu nối chỉ dùng cho test hồi quy; không được nạp bởi bản phát hành.
const { contextBridge, ipcRenderer } = require('electron');
const fixture = ipcRenderer.sendSync('exam-recovery-fixture');
const listeners = new Map(), downloads = [];
let created = false, starts = 0, failStatus = false, reviewing = false;
const ok = data => ({ ok: true, data });
const api = {
  getAuthState: async () => ({ status: 'authenticated', user: { id: 7, username: 'recovery_test', display_name: 'Recovery Test', role: 'user' } }),
  getConnectionStatus: async () => { if (failStatus) { failStatus = false; throw new Error('IPC test failure'); } return { state: 'connected', message: null }; },
  getConnectionSettings: async () => ok({ host: 'fixture', port: 5555 }),
  saveAndConnect: async input => {
    if (input.host === 'fail.test') return { ok: false, error: { code: 'CONNECTION_ERROR', message: 'Không thể kết nối máy chủ thử.', details: {} } };
    const status = { state: 'connected', message: null };
    for (const listener of listeners.get('ConnectionStatus') ?? []) listener(status);
    return ok(status);
  },
  listTopics: async () => ok({ items: fixture.topics, offset: 0, limit: 100, has_more: false }),
  listMyExams: async () => ok({ items: created ? [{ exam_id: 123, mode: 'practice', room_code: null, status: 'running', started_at: fixture.session.exam.started_at, deadline_at: fixture.session.exam.deadline_at, submitted_at: null }] : [], offset: 0, limit: 100, has_more: false }),
  startPractice: async () => { starts++; created = true; return { ok: false, error: { code: 'OUTCOME_UNKNOWN', message: 'Lost response', details: {} } }; },
  getExam: async () => ok({ exam: reviewing ? { ...fixture.session.exam, status: 'finished',
    attempt: { ...fixture.session.exam.attempt, submitted_at: 1100 },
    result: { exam_id: 123, mode: 'practice', user_id: 7, correct_count: 0, question_count: 4 },
  } : fixture.session.exam, server_time: Math.floor(Date.now() / 1000) }),
  getExamAnswers: async () => ok({ exam_id: 123, answers_revision: 0, answer_count: 0, items: [], next_after_position: null }),
  getExamSection: async () => ok({ exam_id: 123, section: fixture.session.exam.sections[0],
    groups: reviewing ? fixture.groups.map(group => ({ ...group, questions: group.questions.map(question => ({ ...question, correct_option_position: question.options[0].position })) })) : fixture.groups,
    next_after_group_position: null }),
  downloadAsset: input => new Promise(resolve => downloads.push({ asset: input.asset_id, resolve })),
};
for (const name of ['AuthState', 'ConnectionStatus', 'RoomListUpdated', 'RoomUpdated', 'ExamStarted', 'ExamClosed', 'SectionChanged', 'AttemptUpdated', 'AttemptSubmitted']) {
  api['on' + name] = listener => { const set = listeners.get(name) ?? new Set(); listeners.set(name, set); set.add(listener); return () => set.delete(listener); };
}
contextBridge.exposeInMainWorld('desktop', api);
contextBridge.exposeInMainWorld('__examRecoveryTest', {
  starts: () => starts,
  review: () => { reviewing = true; },
  failNextStatus: () => { failStatus = true; },
  downloads: () => downloads.map(item => item.asset),
  release: index => downloads[index].resolve(ok(new Uint8Array(fixture.audio))),
});
