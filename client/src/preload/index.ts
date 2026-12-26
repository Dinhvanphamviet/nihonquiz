import { contextBridge, ipcRenderer } from 'electron'
import { IPC_CHANNELS } from '@shared/channels'
import type { DesktopAPI } from '@shared/desktop'
import type { AuthState, ConnectionStatus } from '@shared/ipc'
import type { EventPayloads } from '@shared/protocol'

function roomListener<E extends keyof EventPayloads>(channel: string, listener: (payload: EventPayloads[E]) => void): () => void {
  if (typeof listener !== 'function') throw new TypeError('Expected an event listener')
  const receive = (_event: Electron.IpcRendererEvent, payload: EventPayloads[E]): void => listener(payload)
  ipcRenderer.on(channel, receive)
  return () => { ipcRenderer.removeListener(channel, receive) }
}

export function createDesktopApi(): DesktopAPI {
  return {
    getAppInfo: () => ipcRenderer.invoke(IPC_CHANNELS.getAppInfo),
    connect: () => ipcRenderer.invoke(IPC_CHANNELS.connect),
    disconnect: () => ipcRenderer.invoke(IPC_CHANNELS.disconnect),
    getConnectionStatus: () => ipcRenderer.invoke(IPC_CHANNELS.getConnectionStatus),
    getConnectionSettings: () => ipcRenderer.invoke(IPC_CHANNELS.getConnectionSettings),
    saveAndConnect: input => ipcRenderer.invoke(IPC_CHANNELS.saveAndConnect, input),
    getAuthState: () => ipcRenderer.invoke(IPC_CHANNELS.getAuthState),
    register: input => ipcRenderer.invoke(IPC_CHANNELS.register, input),
    login: input => ipcRenderer.invoke(IPC_CHANNELS.login, input),
    logout: input => input === undefined ? ipcRenderer.invoke(IPC_CHANNELS.logout) : ipcRenderer.invoke(IPC_CHANNELS.logout, input),
    getProfile: input => input === undefined ? ipcRenderer.invoke(IPC_CHANNELS.getProfile) : ipcRenderer.invoke(IPC_CHANNELS.getProfile, input),
    updateProfile: input => ipcRenderer.invoke(IPC_CHANNELS.updateProfile, input),
    listTopics: input => ipcRenderer.invoke(IPC_CHANNELS.listTopics, input),
    listQuestionTypes: input => ipcRenderer.invoke(IPC_CHANNELS.listQuestionTypes, input),
    createRoom: input => ipcRenderer.invoke(IPC_CHANNELS.createRoom, input),
    listRooms: input => ipcRenderer.invoke(IPC_CHANNELS.listRooms, input),
    joinRoom: input => ipcRenderer.invoke(IPC_CHANNELS.joinRoom, input),
    getRoom: input => ipcRenderer.invoke(IPC_CHANNELS.getRoom, input),
    listRoomMembers: input => ipcRenderer.invoke(IPC_CHANNELS.listRoomMembers, input),
    leaveRoom: input => ipcRenderer.invoke(IPC_CHANNELS.leaveRoom, input),
    startRoom: input => ipcRenderer.invoke(IPC_CHANNELS.startRoom, input),
    closeRoom: input => ipcRenderer.invoke(IPC_CHANNELS.closeRoom, input),
    getExam: input => ipcRenderer.invoke(IPC_CHANNELS.getExam, input),
    getExamAnswers: input => ipcRenderer.invoke(IPC_CHANNELS.getExamAnswers, input),
    downloadAsset: input => ipcRenderer.invoke(IPC_CHANNELS.downloadAsset, input),
    getExamSection: input => ipcRenderer.invoke(IPC_CHANNELS.getExamSection, input),
    startPractice: input => ipcRenderer.invoke(IPC_CHANNELS.startPractice, input),
    updateAnswer: input => ipcRenderer.invoke(IPC_CHANNELS.updateAnswer, input),
    clearAnswer: input => ipcRenderer.invoke(IPC_CHANNELS.clearAnswer, input),
    submitExam: input => ipcRenderer.invoke(IPC_CHANNELS.submitExam, input),
    getRoomResults: input => ipcRenderer.invoke(IPC_CHANNELS.getRoomResults, input),
    listMyExams: input => ipcRenderer.invoke(IPC_CHANNELS.listMyExams, input),
    getHistory: input => ipcRenderer.invoke(IPC_CHANNELS.getHistory, input),
    listBankTopics: input => ipcRenderer.invoke(IPC_CHANNELS.listBankTopics, input),
    getBankTypeCatalog: input => ipcRenderer.invoke(IPC_CHANNELS.getBankTypeCatalog, input ?? {}),
    listBankQuestions: input => ipcRenderer.invoke(IPC_CHANNELS.listBankQuestions, input),
    getBankQuestion: input => ipcRenderer.invoke(IPC_CHANNELS.getBankQuestion, input),
    createBankQuestion: input => ipcRenderer.invoke(IPC_CHANNELS.createBankQuestion, input),
    updateBankQuestion: input => ipcRenderer.invoke(IPC_CHANNELS.updateBankQuestion, input),
    setBankQuestionActive: input => ipcRenderer.invoke(IPC_CHANNELS.setBankQuestionActive, input),
    listBankAssets: input => ipcRenderer.invoke(IPC_CHANNELS.listBankAssets, input),
    uploadBankAsset: input => ipcRenderer.invoke(IPC_CHANNELS.uploadBankAsset, input),
    previewBankAsset: input => ipcRenderer.invoke(IPC_CHANNELS.previewBankAsset, input),
    cancelBankUpload: () => ipcRenderer.invoke(IPC_CHANNELS.cancelBankUpload),
    onBankUploadProgress: listener => {
      if (typeof listener !== 'function') throw new TypeError('Expected an upload listener')
      const receive = (_event: Electron.IpcRendererEvent, progress: import('@shared/ipc').BankUploadProgress) => listener(progress)
      ipcRenderer.on(IPC_CHANNELS.bankUploadProgress, receive)
      return () => { ipcRenderer.removeListener(IPC_CHANNELS.bankUploadProgress, receive) }
    },
    onRoomListUpdated: listener => roomListener<'ROOM_LIST_UPDATED'>(IPC_CHANNELS.roomListUpdated, listener),
    onRoomUpdated: listener => roomListener<'ROOM_UPDATED'>(IPC_CHANNELS.roomUpdated, listener),
    onExamStarted: listener => roomListener<'EXAM_STARTED'>(IPC_CHANNELS.examStarted, listener),
    onSectionChanged: listener => roomListener<'SECTION_CHANGED'>(IPC_CHANNELS.sectionChanged, listener),
    onAttemptUpdated: listener => roomListener<'ATTEMPT_UPDATED'>(IPC_CHANNELS.attemptUpdated, listener),
    onAttemptSubmitted: listener => roomListener<'ATTEMPT_SUBMITTED'>(IPC_CHANNELS.attemptSubmitted, listener),
    onExamClosed: listener => roomListener<'EXAM_CLOSED'>(IPC_CHANNELS.examClosed, listener),
    onAuthState: listener => {
      if (typeof listener !== 'function') throw new TypeError('Expected an auth state listener')
      const receive = (_event: Electron.IpcRendererEvent, state: AuthState): void => { listener(state) }
      ipcRenderer.on(IPC_CHANNELS.authStateChanged, receive)
      return () => { ipcRenderer.removeListener(IPC_CHANNELS.authStateChanged, receive) }
    },
    onConnectionStatus: listener => {
      if (typeof listener !== 'function') throw new TypeError('Expected a connection status listener')
      const receive = (_event: Electron.IpcRendererEvent, status: ConnectionStatus): void => { listener(status) }
      ipcRenderer.on(IPC_CHANNELS.connectionStatusChanged, receive)
      return () => { ipcRenderer.removeListener(IPC_CHANNELS.connectionStatusChanged, receive) }
    },
  }
}

contextBridge.exposeInMainWorld('desktop', createDesktopApi())
