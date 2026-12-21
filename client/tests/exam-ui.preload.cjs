// Test-only bridge. This file is never imported by the packaged application's preload.
const { contextBridge } = require('electron')
let auth = {status:'authenticated',user:{id:7,username:'ui_preview',display_name:'UI Preview',role:'user'}}
const listeners = new Map(), calls = []
const api = {
  getAuthState: async () => auth,
  getConnectionStatus: async () => ({state:'connected',message:null}),
  getConnectionSettings: async () => ({ok:true,data:null}),
  listMyExams: async () => ({ok:true,data:{items:[],offset:0,limit:100,has_more:false}}),
}
for (const name of ['AuthState','ConnectionStatus','RoomListUpdated','RoomUpdated','ExamStarted','ExamClosed','SectionChanged','AttemptUpdated','AttemptSubmitted']) {
  api['on'+name] = fn => { const set=listeners.get(name) ?? new Set();listeners.set(name,set);set.add(fn);return()=>set.delete(fn) }
}
for (const name of ['startPractice','getExam','getExamAnswers','getExamSection','downloadAsset','updateAnswer','clearAnswer','submitExam','getRoomResults']) {
  api[name] = async () => { calls.push(name);throw new Error('UI preview must not call a real exam API') }
}
contextBridge.exposeInMainWorld('desktop',api)
contextBridge.exposeInMainWorld('__examUiTest',{
  calls:()=>calls.slice(),
  switchUser:id=>{auth={...auth,user:{...auth.user,id}};for(const fn of listeners.get('AuthState') ?? [])fn(auth)},
})
