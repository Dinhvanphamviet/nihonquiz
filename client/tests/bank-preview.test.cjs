const {test}=require('node:test')
const assert=require('node:assert/strict')
const fs=require('node:fs'),path=require('node:path'),ts=require('typescript')
const flush=()=>new Promise(resolve=>setImmediate(resolve))
function harness(t,read){
  const effects=[],states=[],created=[],revoked=[]
  const before={window:global.window,create:URL.createObjectURL,revoke:URL.revokeObjectURL}
  global.window={desktop:{previewBankAsset:read}}
  URL.createObjectURL=()=>{const url=`blob:preview-${created.length}`;created.push(url);return url}
  URL.revokeObjectURL=url=>revoked.push(url)
  t.after(()=>{global.window=before.window;URL.createObjectURL=before.create;URL.revokeObjectURL=before.revoke})
  const react={useState:value=>[value,next=>states.push(next)],useEffect:effect=>effects.push(effect)}
  const source=ts.transpileModule(fs.readFileSync(path.join(__dirname,'../src/renderer/features/bank/components/contentEditor.tsx'),'utf8'),{compilerOptions:{module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2022,jsx:ts.JsxEmit.ReactJSX}}).outputText
  const module={exports:{}}
  const requireLocal=name=>name==='react'?react:name==='../model/useBank'?{bankData:async promise=>{const result=await promise;if(!result.ok)throw new Error(result.error.message);return result.data}}:name==='react/jsx-runtime'?require(name):{}
  new Function('require','module','exports',source)(requireLocal,module,module.exports)
  module.exports.MediaPreview({assetId:'mock-audio',autoLoad:true,presentation:'dialog'})
  return {setup:effects[0],states,created,revoked}
}
const result={ok:true,data:{metadata:{kind:'audio',media_type:'audio/wav'},bytes:new Uint8Array([1,2,3])}}
test('StrictMode setup-cleanup-setup sends one preview and releases its URL on close',async t=>{
  let calls=0,resolve
  const pending=new Promise(done=>{resolve=done})
  const h=harness(t,()=>{calls++;return calls===1?pending:Promise.resolve({ok:false,error:{message:'Preview already running'}})})
  h.setup()();const close=h.setup();await flush()
  assert.equal(calls,1)
  resolve(result);await flush()
  assert.equal(h.states.at(-1).error,'');assert.equal(h.created.length,1)
  close();assert.deepEqual(h.revoked,h.created)
})
test('closing before loading starts sends no request',async t=>{
  let calls=0
  const h=harness(t,async()=>{calls++;return result})
  h.setup()();await flush()
  assert.equal(calls,0);assert.equal(h.created.length,0)
})
test('closing during download ignores its late bytes without creating a Blob URL',async t=>{
  let resolve
  const pending=new Promise(done=>{resolve=done})
  const h=harness(t,()=>pending),close=h.setup();await flush();close()
  resolve(result);await flush();assert.equal(h.created.length,0)
})
test('preview retains a useful server error instead of hiding it',async t=>{
  const h=harness(t,async()=>({ok:false,error:{message:'Không tìm thấy tệp media.'}}))
  const close=h.setup();await flush()
  assert.equal(h.states.at(-1).error,'Không tìm thấy tệp media.');close()
})
