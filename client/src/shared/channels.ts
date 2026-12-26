export const IPC_CHANNELS = {
  getAppInfo: 'app:get-info',
  connect: 'connection:connect',
  disconnect: 'connection:disconnect',
  getConnectionStatus: 'connection:get-status',
  getConnectionSettings: 'connection:get-settings',
  saveAndConnect: 'connection:save-and-connect',
  connectionStatusChanged: 'connection:status-changed',
  getAuthState: 'auth:get-state',
  authStateChanged: 'auth:state-changed',
  register: 'auth:register',
  login: 'auth:login',
  logout: 'auth:logout',
  getProfile: 'account:get-profile',
  updateProfile: 'account:update-profile',
  listTopics: 'catalog:list-topics',
  listQuestionTypes: 'catalog:list-question-types',
  createRoom: 'rooms:create',
  listRooms: 'rooms:list',
  joinRoom: 'rooms:join',
  getRoom: 'rooms:get',
  listRoomMembers: 'rooms:list-members',
  leaveRoom: 'rooms:leave',
  startRoom: 'rooms:start',
  closeRoom: 'rooms:close',
  getRoomResults: 'rooms:get-results',
  startPractice: 'practice:start',
  listMyExams: 'history:list-my-exams',
  getExam: 'exam:get',
  getExamAnswers: 'exam:get-answers',
  getExamSection: 'exam:get-section',
  downloadAsset: 'exam:download-asset',
  updateAnswer: 'exam:update-answer',
  clearAnswer: 'exam:clear-answer',
  submitExam: 'exam:submit',
  getHistory: 'history:get',
  listBankTopics: 'bank:list-topics',
  getBankTypeCatalog: 'bank:get-type-catalog',
  listBankQuestions: 'bank:list-questions',
  getBankQuestion: 'bank:get-question',
  createBankQuestion: 'bank:create-question',
  updateBankQuestion: 'bank:update-question',
  setBankQuestionActive: 'bank:set-question-active',
  listBankAssets: 'bank:list-assets',
  uploadBankAsset: 'bank:upload-asset',
  previewBankAsset: 'bank:preview-asset',
  cancelBankUpload: 'bank:cancel-upload',
  bankUploadProgress: 'bank:upload-progress',
  roomListUpdated: 'events:room-list-updated',
  roomUpdated: 'events:room-updated',
  examStarted: 'events:exam-started',
  sectionChanged: 'events:section-changed',
  attemptUpdated: 'events:attempt-updated',
  attemptSubmitted: 'events:attempt-submitted',
  examClosed: 'events:exam-closed',
} as const

export const ROOM_METHODS = {
  listTopics: 'LIST_TOPICS', listQuestionTypes: 'LIST_QUESTION_TYPES',
  createRoom: 'CREATE_ROOM', listRooms: 'LIST_ROOMS', joinRoom: 'JOIN_ROOM',
  getRoom: 'GET_ROOM', listRoomMembers: 'LIST_ROOM_MEMBERS',
  leaveRoom: 'LEAVE_ROOM', startRoom: 'START_ROOM', closeRoom: 'CLOSE_ROOM',
} as const

export const EXAM_METHODS = {
  getExam: 'GET_EXAM', getExamAnswers: 'GET_EXAM_ANSWERS', getExamSection: 'GET_EXAM_SECTION',
  startPractice: 'START_PRACTICE', updateAnswer: 'UPDATE_ANSWER', clearAnswer: 'CLEAR_ANSWER',
  submitExam: 'SUBMIT_EXAM', getRoomResults: 'GET_ROOM_RESULTS',
} as const

export const EXAM_EVENTS = {
  sectionChanged: 'SECTION_CHANGED', attemptUpdated: 'ATTEMPT_UPDATED', attemptSubmitted: 'ATTEMPT_SUBMITTED',
} as const

export const HISTORY_METHODS = { listMyExams: 'LIST_MY_EXAMS', getHistory: 'GET_HISTORY' } as const

export const ROOM_EVENTS = {
  roomListUpdated: 'ROOM_LIST_UPDATED', roomUpdated: 'ROOM_UPDATED',
  examStarted: 'EXAM_STARTED', examClosed: 'EXAM_CLOSED',
} as const

export const BANK_METHODS = {
  listBankTopics: 'BANK_LIST_TOPICS',
  getBankTypeCatalog: 'BANK_GET_TYPE_CATALOG', listBankQuestions: 'BANK_LIST_QUESTIONS', getBankQuestion: 'BANK_GET_QUESTION',
  createBankQuestion: 'BANK_CREATE_QUESTION', updateBankQuestion: 'BANK_UPDATE_QUESTION', setBankQuestionActive: 'BANK_SET_QUESTION_ACTIVE',
  listBankAssets: 'BANK_LIST_ASSETS',
} as const
