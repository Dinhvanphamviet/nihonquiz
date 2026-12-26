const assert = require('node:assert/strict')
const { test } = require('node:test')
const fs = require('node:fs'), path = require('node:path'), ts = require('typescript'), { createHash } = require('node:crypto')
function loader() {
  const cache = new Map()
  return function load(file) {
    file = path.resolve(__dirname, '../src', file)
    if (cache.has(file)) return cache.get(file).exports
    const module = { exports: {} }; cache.set(file, module)
    const code = ts.transpileModule(fs.readFileSync(file, 'utf8'), { compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 } }).outputText
    const local = name => name.startsWith('@shared/') ? load(`shared/${name.slice(8)}.ts`) : name.startsWith('.') ? load(path.resolve(path.dirname(file),`${name}.ts`)) : require(name)
    new Function('exports','require','module',code)(module.exports,local,module)
    return module.exports
  }
}
const load = loader(), { BankController } = load('main/bank/bank-controller.ts'), { RequestError } = load('main/network/request-broker.ts')
const user = { id: 1, role: 'admin', username: 'admin', display_name: 'Admin' }
const deferred = () => { let resolve, reject; const promise = new Promise((yes,no)=>{resolve=yes;reject=no}); return {promise,resolve,reject} }
const flush = async () => { for(let i=0;i<20;++i) await Promise.resolve() }
const metadata = bytes => ({ id:'media-v1',kind:'image',media_type:'image/png',byte_size:bytes.length,sha256:createHash('sha256').update(bytes).digest('hex') })
function fixture(t, send = async()=>({})) {
  let state = {status:'authenticated',user}, listeners = new Set(), calls=[], failures=[]
  const auth = {getAuthState:()=>state,onAuthState(fn){listeners.add(fn);return()=>listeners.delete(fn)},handleAuthenticatedRequestFailure(error,generation){failures.push({error,generation})}}
  const network={state:'connected',connectionGeneration:1,sendRequest:async(action,input)=>{calls.push({action,input});return send(action,input)}}
  const controller=new BankController(network,auth);t.after(()=>controller.dispose())
  return {controller,network,calls,failures,listeners,setAuth(next){state=next;for(const fn of listeners)fn(next)}}
}

test('admin calls require current auth/role and valid payload; errors never expose private details',async t=>{
  const e=fixture(t)
  e.setAuth({status:'unauthenticated',user:null})
  assert.equal((await e.controller.sendBankRequest('BANK_LIST_QUESTIONS',{})).error.code,'AUTH_REQUIRED')
  e.setAuth({status:'authenticated',user:{...user,role:'user'}})
  assert.equal((await e.controller.sendBankRequest('BANK_LIST_QUESTIONS',{})).error.code,'FORBIDDEN')
  e.setAuth({status:'authenticated',user})
  assert.equal((await e.controller.sendBankRequest('BANK_LIST_QUESTIONS',{limit:null})).error.code,'INVALID_PAYLOAD')
  assert.equal(e.calls.length,0)
  e.network.sendRequest=async()=>{throw new RequestError('SERVER_BUSY','SQL password /private/root')}
  const result=await e.controller.sendBankRequest('BANK_LIST_QUESTIONS',{})
  assert.equal(result.error.code,'SERVER_BUSY');assert.equal(JSON.stringify(result).includes('private'),false)
})

test('writes serialize, retain nullable filters, and distinguish stale reads from uncertain writes',async t=>{
  const pending=deferred(),e=fixture(t,()=>pending.promise)
  const first=e.controller.sendBankRequest('BANK_SET_QUESTION_ACTIVE',{question_id:1,is_active:false})
  assert.equal((await e.controller.sendBankRequest('BANK_SET_QUESTION_ACTIVE',{question_id:2,is_active:false})).error.code,'INVALID_STATE')
  e.network.connectionGeneration++
  pending.resolve({group:{id:1}})
  assert.equal((await first).error.code,'OUTCOME_UNKNOWN')
  const read=deferred();e.network.sendRequest=()=>read.promise
  const loading=e.controller.sendBankRequest('BANK_LIST_QUESTIONS',{jlpt_level:null,question_type:null})
  e.setAuth({status:'unauthenticated',user:null});read.resolve({items:[],limit:20,offset:0,has_more:false})
  assert.equal((await loading).error.code,'CONNECTION_CLOSED')
})

test('known authentication rejection keeps its code even when the failure hook closes the session',async t=>{
  const e=fixture(t,async()=>{throw new RequestError('INVALID_SESSION','secret')})
  // Main session handling may synchronously change auth while processing this response.
  e.controller.auth.handleAuthenticatedRequestFailure=()=>e.setAuth({status:'unauthenticated',user:null})
  assert.equal((await e.controller.sendBankRequest('BANK_SET_QUESTION_ACTIVE',{question_id:1,is_active:false})).error.code,'INVALID_SESSION')
})

test('upload sends bounded sequential chunks, verifies the result and cleans progress listeners',async t=>{
  const bytes=Buffer.alloc(100001,7), events=[], received=[]
  const e=fixture(t,async(action,input)=>{
    if(action==='BANK_UPLOAD_BEGIN')return {upload_id:'upload',next_offset:0,byte_size:bytes.length,expires_at:999}
    if(action==='BANK_UPLOAD_CHUNK'){const part=Buffer.from(input.data_base64,'base64');assert.ok(part.length<=49152);received.push(part);return {upload_id:'upload',next_offset:input.offset+part.length,byte_size:bytes.length,expires_at:999}}
    if(action==='BANK_UPLOAD_FINISH')return {asset:metadata(bytes)}
    throw new Error('Unexpected action')
  })
  const off=e.controller.onProgress(progress=>events.push(progress))
  const result=await e.controller.uploadAsset({kind:'image',media_type:'image/png',bytes})
  assert.deepEqual(result,{ok:true,data:metadata(bytes)})
  assert.deepEqual(Buffer.concat(received),bytes)
  assert.deepEqual(events.map(item=>item.sent),[0,49152,98304,100001,100001])
  assert.equal(events.at(-1).phase,'finishing')
  assert.deepEqual(e.calls.map(item=>item.action),['BANK_UPLOAD_BEGIN','BANK_UPLOAD_CHUNK','BANK_UPLOAD_CHUNK','BANK_UPLOAD_CHUNK','BANK_UPLOAD_FINISH'])
  off();e.controller.dispose();assert.equal(e.listeners.size,0)
})

test('cancel after an in-flight chunk aborts only this upload and never calls FINISH',async t=>{
  const bytes=Buffer.alloc(70000),chunk=deferred()
  const e=fixture(t,async(action)=>action==='BANK_UPLOAD_BEGIN'?{upload_id:'u',next_offset:0,byte_size:bytes.length,expires_at:999}:action==='BANK_UPLOAD_CHUNK'?chunk.promise:{})
  const pending=e.controller.uploadAsset({kind:'image',media_type:'image/png',bytes})
  await flush();assert.equal(e.calls.at(-1).action,'BANK_UPLOAD_CHUNK')
  assert.equal(e.controller.cancelUpload().ok,true)
  chunk.resolve({upload_id:'u',next_offset:49152,byte_size:bytes.length,expires_at:999})
  assert.equal((await pending).error.code,'UPLOAD_CANCELLED')
  assert.deepEqual(e.calls.map(item=>item.action),['BANK_UPLOAD_BEGIN','BANK_UPLOAD_CHUNK','BANK_UPLOAD_ABORT'])
})

test('lost FINISH reply is uncertain, not retried; cleanup never goes to a replacement connection',async t=>{
  const bytes=Buffer.from('abc'),finish=deferred()
  const e=fixture(t,async(action,input)=>action==='BANK_UPLOAD_BEGIN'?{upload_id:'u',next_offset:0,byte_size:3,expires_at:999}:action==='BANK_UPLOAD_CHUNK'?{upload_id:'u',next_offset:3,byte_size:3,expires_at:999}:finish.promise)
  const pending=e.controller.uploadAsset({kind:'image',media_type:'image/png',bytes})
  await flush();assert.equal(e.controller.cancelUpload().error.code,'INVALID_STATE')
  e.network.connectionGeneration++
  finish.reject(new RequestError('REQUEST_TIMEOUT','private',true))
  assert.equal((await pending).error.code,'OUTCOME_UNKNOWN')
  assert.equal(e.calls.filter(call=>call.action==='BANK_UPLOAD_FINISH').length,1)
  assert.equal(e.calls.some(call=>call.action==='BANK_UPLOAD_ABORT'),false)
})

test('preview advances short metadata pages by actual count and validates chunks/hash',async t=>{
  const bytes=Buffer.alloc(70001,9),asset=metadata(bytes)
  const e=fixture(t,async(action,input)=>{
    if(action==='BANK_LIST_ASSETS')return input.offset===0?{items:[{...asset,id:'other'}],limit:100,offset:0,has_more:true}:{items:[asset],limit:100,offset:1,has_more:false}
    const part=bytes.subarray(input.offset,input.offset+input.length)
    return {asset_id:asset.id,offset:input.offset,byte_size:bytes.length,data_base64:part.toString('base64'),eof:input.offset+part.length===bytes.length}
  })
  const result=await e.controller.previewAsset({asset_id:asset.id})
  assert.equal(result.ok,true);assert.deepEqual(Buffer.from(result.data.bytes),bytes)
  assert.deepEqual(e.calls.filter(call=>call.action==='BANK_LIST_ASSETS').map(call=>call.input.offset),[0,1])
  e.network.sendRequest=async(action)=>action==='BANK_LIST_ASSETS'?{items:[asset],has_more:false}:{asset_id:asset.id,offset:1,byte_size:bytes.length,data_base64:'AQ==',eof:true}
  assert.equal((await e.controller.previewAsset({asset_id:asset.id})).error.code,'INTERNAL_ERROR')
})

test('oversized IPC bytes and unauthenticated preview are rejected before transport',async t=>{
  const e=fixture(t)
  assert.equal((await e.controller.uploadAsset({kind:'image',media_type:'image/png',bytes:new Uint8Array(104857601)})).error.code,'PAYLOAD_TOO_LARGE')
  e.setAuth({status:'unauthenticated',user:null})
  assert.equal((await e.controller.previewAsset({asset_id:'asset'})).error.code,'AUTH_REQUIRED')
  assert.equal(e.calls.length,0)
})

test('read-to-edit normalizes only legacy stimulus positions and leaves the source snapshot intact',()=>{
  const {prepareEntryEdit,referenceIds,reorder,validEditorInput}=load('renderer/features/bank/model/editor.ts')
  const source={id:9,is_active:false,difficulty:null,transcript:'private',instructions:{blocks:[]},stimuli:[{position:5,label:null,content:{blocks:[{type:'marked_text',id:'target',text:'漢字'}]}},{position:2,label:'old',content:{blocks:[]}}],question:{id:8,position:1,topic_id:1,difficulty:1,jlpt_level:null,question_type:null,prompt:{blocks:[]},target_ref_id:'target',correct_option_position:1,is_active:true,options:[{position:1,presentation:'number_only',content:null}]},eligible_now:false,jlpt_options_valid:null,is_referenced:true,assets:[]}
  const old=JSON.stringify(source),input=prepareEntryEdit(source)
  assert.deepEqual(input.stimuli.map(item=>item.position),[1,2]);assert.equal(input.stimuli[1].content.blocks[0].id,'target')
  assert.equal(input.question.id,undefined);assert.equal(input.question.target_ref_id,'target')
  assert.equal(JSON.stringify(source),old);assert.equal(validEditorInput(input),true)
  assert.deepEqual(referenceIds(input.stimuli.map(item=>item.content)),['target'])
  assert.deepEqual(reorder([1,2],0,1),[2,1]);assert.equal(validEditorInput({...input,question:{...input.question,topic_id:0}}),false)
})


test('unmounted admin page neither starts a late write nor navigates from its completion',async()=>{
  const pending=deferred(),cleanups=[];let calls=0
  const operations={pending:false,error:'',uncertain:false,acknowledge(){},async write(call){++calls;return call()}}
  const react={createContext:()=>({}),useContext:()=>operations,useRef:()=>({current:false}),useEffect(effect){cleanups.push(effect())}}
  const source=ts.transpileModule(fs.readFileSync(path.join(__dirname,'../src/renderer/features/bank/model/useBank.tsx'),'utf8'),{compilerOptions:{module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2022,jsx:ts.JsxEmit.ReactJSX}}).outputText
  const module={exports:{}}
  new Function('require','module','exports',source)(name=>name==='react'?react:name.startsWith('@/')||name==='../components/bankConfirm'?{}:require(name),module,module.exports)
  const scoped=module.exports.useBank(), running=scoped.write(()=>pending.promise)
  cleanups.forEach(stop=>stop())
  pending.resolve({question_id:42})
  assert.equal(await running,undefined)
  assert.equal(await scoped.write(async()=>({question_id:43})),undefined)
  assert.equal(calls,1)
})


function oneTyped(code='text_grammar',id=7){
  const {newEntry}=load('renderer/features/bank/model/editor.ts'),entry=newEntry(1)
  return {...entry,id,question:{...entry.question,jlpt_level:'N5',question_type:code}}
}
test('question filters are forwarded; removed group filters are rejected before transport',async t=>{
  const e=fixture(t,async()=>({items:[],limit:1,offset:2,has_more:false}))
  const input={topic_id:1,question_difficulty:2,jlpt_level:null,limit:1,offset:2}
  assert.equal((await e.controller.sendBankRequest('BANK_LIST_QUESTIONS',input)).ok,true)
  assert.deepEqual(e.calls[0].input,input)
  for(const entry_kind of ['single','group',null,undefined,'all',0])assert.equal((await e.controller.sendBankRequest('BANK_LIST_QUESTIONS',{entry_kind})).error.code,'INVALID_PAYLOAD')
  assert.equal((await e.controller.sendBankRequest('BANK_LIST_QUESTIONS',{group_difficulty:1})).error.code,'INVALID_PAYLOAD')
  assert.equal(e.calls.length,1)
})


test('resetting question filters omits undefined values and preserves explicit null without mutation',()=>{
  const {updateBankFilter}=load('renderer/features/bank/model/filters.ts')
  const source={topic_id:2,jlpt_level:'N5',question_difficulty:3},before=JSON.stringify(source)
  assert.deepEqual(updateBankFilter(source,{question_difficulty:undefined,jlpt_level:null}),{topic_id:2,jlpt_level:null})
  assert.deepEqual(updateBankFilter({question_type:null}),{question_type:null})
  assert.equal(JSON.stringify(source),before)
})

const authoring=load('renderer/features/bank/model/authoring.ts')
test('catalog authoring normalizes only empty options and preserves existing rich choices/targets across type changes',()=>{
  const {newQuestion}=load('renderer/features/bank/model/editor.ts')
  const types=[{code:'grammar_form',option_count:4,levels:['N5']},{code:'listening_quick',option_count:3,levels:['N5']}]
  const empty=newQuestion(1),four=authoring.setQuestionType(empty,'N5',types[0]),three=authoring.setQuestionType(empty,'N5',types[1])
  assert.equal(empty.options.length,2);assert.equal(four.options.length,4)
  assert.equal(three.options.length,3);assert.ok(three.options.every(o=>o.presentation==='number_only'&&o.content===null))
  const rich={...four,target_ref_id:'keep',correct_option_position:4,options:four.options.map(o=>({...o,content:{blocks:[{type:'ruby',base:'日',reading:'にち'}]}}))}
  const before=JSON.stringify(rich),changed=authoring.setQuestionType(rich,'N5',types[1])
  assert.deepEqual(changed.options,rich.options);assert.equal(changed.target_ref_id,'keep');assert.equal(changed.correct_option_position,4)
  const custom=authoring.setQuestionType(changed,null,undefined);assert.equal(custom.jlpt_level,null);assert.equal(custom.question_type,null)
  assert.equal(JSON.stringify(rich),before)
})
test('composition visual controls keep rich prompt and reference IDs intact and move exactly one star',()=>{
  const source={blocks:[{type:'ruby',base:'私',reading:'わたし'}]},before=JSON.stringify(source)
  const prompt=authoring.addCompositionSlots(source,['a','b','c','d'])
  assert.equal(authoring.compositionSlots(prompt).length,4)
  const changed=authoring.chooseStar(prompt,'a'),slots=authoring.compositionSlots(changed)
  assert.deepEqual(slots.map(s=>s.id),['a','b','c','d']);assert.deepEqual(slots.map(s=>s.type),['star','blank','blank','blank'])
  assert.deepEqual(changed.blocks[0],source.blocks[0]);assert.equal(JSON.stringify(source),before)
  assert.equal(authoring.chooseStar(prompt,'missing'),prompt)
  assert.equal(authoring.compositionSlots({blocks:[...prompt.blocks,{type:'blank',id:'extra'}]}).length,0)
  assert.throws(()=>authoring.addCompositionSlots(source,['a','a','b','c']))
})
test('target picker limits text grammar to stimulus blanks and composition to the current prompt star',()=>{
  const group=oneTyped('text_grammar'),q=group.question
  group.stimuli=[{position:1,label:null,content:{blocks:[{type:'text',text:'本文'},{type:'blank',id:'stim-gap'},{type:'marked_text',id:'word',text:'語'},{type:'star',id:'shared-star'}]}}]
  q.prompt={blocks:[{type:'blank',id:'prompt-gap'},{type:'star',id:'star'}]}
  assert.deepEqual(authoring.referenceChoices(group,q).map(x=>x.value),['stim-gap'])
  assert.deepEqual(authoring.referenceChoices(group,{...q,question_type:'sentence_composition'}).map(x=>x.value),['star'])
  assert.ok(authoring.referenceChoices(group,{...q,question_type:'grammar_form'}).some(x=>x.value==='word'))
})

test('six authoring policies cover all 21 catalog codes; outline uses four numbers and catalog still owns count',()=>{
  const {authoringPolicies,authoringPolicy}=load('renderer/features/bank/model/authoringPolicy.ts')
  assert.equal(Object.keys(authoringPolicies).length,21)
  const counts={};for(const policy of Object.values(authoringPolicies))counts[policy.family]=(counts[policy.family]??0)+1
  assert.deepEqual(counts,{text:7,composition:1,cloze:1,reading:6,'listening-choice':3,'listening-numbered':3})
  for(const code of ['listening_outline','listening_utterance','listening_quick']){
    const count=code==='listening_outline'?4:3
    const q=load('renderer/features/bank/model/editor.ts').newQuestion(1)
    const result=authoring.setQuestionType(q,'N3',{code,option_count:count})
    assert.equal(result.options.length,count);assert.ok(result.options.every(option=>option.presentation==='number_only'&&option.content===null))
  }
  assert.equal(authoringPolicy({code:'listening_integrated'}).variant,'integrated')
  assert.equal(authoringPolicy({code:'reading_information'}).promptImage,true)
  assert.equal(authoringPolicy({code:'listening_task'}).choiceImage,true)
  assert.equal(authoringPolicy({code:'kanji_reading'}).promptAudio,false)
  assert.equal(authoringPolicy().variant,'custom')
})

test('attachment append/replace/remove edits only the selected nested media and preserves rich documents',()=>{
  const {documentMedia,appendDocumentMedia,updateDocumentMedia}=load('renderer/features/bank/model/documentMedia.ts')
  const doc={blocks:[{type:'text',text:'Before'},{type:'paragraph',children:[{type:'marked_text',id:'word',text:'語',underline:true},
    {type:'image',asset_version_id:'same',alt:'original'},{type:'audio',asset_version_id:'audio-v1'}]},
    {type:'image',asset_version_id:'same',alt:'second'},{type:'table',children:[{type:'table_row',children:[{type:'table_cell',children:[{type:'ruby',base:'日',reading:'にち'}]}]}]}]}
  const before=JSON.stringify(doc),media=documentMedia(doc)
  assert.deepEqual(media.map(m=>m.path),[[1,1],[1,2],[2]])
  const changed=updateDocumentMedia(doc,media[0].path,{...media[0].node,asset_version_id:'new'})
  assert.equal(changed.blocks[1].children[1].alt,'original');assert.equal(changed.blocks[2].asset_version_id,'same')
  const removed=updateDocumentMedia(changed,[1,2],null)
  assert.equal(documentMedia(removed).length,2);assert.equal(removed.blocks[1].children[0].id,'word')
  assert.deepEqual(removed.blocks[3],doc.blocks[3]);assert.equal(removed.blocks[0].text,'Before')
  const added=appendDocumentMedia(removed,'audio','audio-v2')
  assert.equal(added.blocks.at(-1).asset_version_id,'audio-v2');assert.equal(JSON.stringify(doc),before)
  assert.equal(updateDocumentMedia(doc,[99],null),doc);assert.equal(updateDocumentMedia(doc,[0],null),doc)
})

test('option presentation conversion is explicit and ordering keeps the correct answer attached to content',()=>{
  const {applyOptionTemplate,reorderChoices}=load('renderer/features/bank/model/authoringOptions.ts')
  const q=oneTyped('listening_integrated').question
  q.options=[1,2,3,4].map(position=>({position,presentation:'content',content:{blocks:[{type:'image',asset_version_id:`p${position}`}]}}));q.correct_option_position=2
  const before=JSON.stringify(q),changed=reorderChoices(q,[q.options[1],q.options[0],q.options[2],q.options[3]])
  assert.equal(changed.correct_option_position,1);assert.equal(changed.options[0].content.blocks[0].asset_version_id,'p2')
  const numbered=applyOptionTemplate(q,4,'number_only')
  assert.equal(numbered.correct_option_position,2);assert.ok(numbered.options.every(o=>o.content===null))
  assert.deepEqual(applyOptionTemplate(q,4,'content').options,q.options)
  assert.equal(applyOptionTemplate({...q,correct_option_position:4},3,'number_only').correct_option_position,3)
  assert.equal(JSON.stringify(q),before)
})

test('single listening question keeps prompt audio and draft answer content',()=>{
  const {authoringIssues}=load('renderer/features/bank/model/authoring.ts')
  const entry=oneTyped('listening_quick')
  entry.is_active=false
  entry.question.prompt={blocks:[{type:'audio',asset_version_id:'audio'}]}
  assert.deepEqual(authoringIssues(entry,[{code:"listening_quick",category:"listening",levels:["N5"]}]),[])
})
test('authoring feedback covers all catalog families, private transcript, active media/reading requirements and draft semantics',()=>{
  const types=[{code:'reading_integrated',category:'reading',levels:['N1']},{code:'listening_utterance',category:'listening',levels:['N5']},{code:'sentence_composition',category:'grammar',levels:['N5']}]
  const group=oneTyped('listening_utterance');group.is_active=true;group.transcript='private'
  let issues=authoring.authoringIssues(group,types)
  assert.ok(issues.some(i=>i.message.includes('âm thanh')));assert.ok(issues.some(i=>i.message.includes('ảnh')))
  group.stimuli=[{position:1,label:null,content:{blocks:[{type:'audio',asset_version_id:'a'},{type:'image',asset_version_id:'i'}]}}]
  assert.equal(authoring.authoringIssues(group,types).length,0)
  group.question={...group.question,question_type:'reading_integrated',jlpt_level:'N1'}
  assert.ok(authoring.authoringIssues(group,types).some(i=>i.message.includes('hai đoạn')))
  group.is_active=false;assert.equal(authoring.authoringIssues(group,types).length,0)
  group.question.target_ref_id='missing'
  assert.ok(authoring.authoringIssues(group,types).some(i=>i.field.endsWith('target')))
  group.question.target_ref_id=null;group.question.topic_id=0
  assert.ok(authoring.authoringIssues(group,types).some(i=>i.field.endsWith('topic')))
  group.is_active=true;group.question.is_active=false
  assert.ok(authoring.authoringIssues(group,types).some(i=>i.message.includes('đang tắt')))
})


test('topic classification uses the four Vietnamese names, not database IDs',()=>{
  const {topicCategory}=load('renderer/features/bank/model/questionClassification.ts')
  assert.equal(topicCategory(' TỪ VỰNG '),'vocabulary')
  assert.equal(topicCategory('Ngữ pháp'.normalize('NFD')),'grammar')
  assert.equal(topicCategory('Đọc hiểu'),'reading');assert.equal(topicCategory('Nghe hiểu'),'listening')
  assert.equal(topicCategory('Other'),undefined)
})
test('type choices intersect level and selected topic; catalog owns the supported levels',()=>{
  const {questionTypeChoices}=load('renderer/features/bank/model/questionClassification.ts')
  const types=[{code:'kanji_reading',category:'vocabulary',levels:['N5','N1']},{code:'orthography',category:'vocabulary',levels:['N5','N2']},{code:'word_formation',category:'vocabulary',levels:['N2']},{code:'grammar_form',category:'grammar',levels:['N5','N1']}]
  const topic={id:918,name:'Từ vựng'}
  assert.deepEqual(questionTypeChoices(types,'N5',topic).map(t=>t.code),['kanji_reading','orthography'])
  assert.deepEqual(questionTypeChoices(types,'N2',topic).map(t=>t.code),['orthography','word_formation'])
  assert.deepEqual(questionTypeChoices(types,'N1',topic).map(t=>t.code),['kanji_reading'])
  assert.deepEqual(questionTypeChoices(types,'N5',{id:2,name:'Ngữ pháp'}).map(t=>t.code),['grammar_form'])
  assert.deepEqual(questionTypeChoices(types,null,topic),[]);assert.deepEqual(questionTypeChoices(types,'N5'),[])
})
test('changing level/topic clears incompatible paired metadata without selecting a fallback or losing content',()=>{
  const {changeQuestionSelection}=load('renderer/features/bank/model/questionClassification.ts')
  const q={...oneTyped('kanji_reading').question,topic_id:81,target_ref_id:'keep',prompt:{blocks:[{type:'marked_text',id:'keep',text:'日本'},{type:'audio',asset_version_id:'audio'}]},correct_option_position:2}
  const types=[{code:'kanji_reading',category:'vocabulary',levels:['N5','N1']},{code:'grammar_form',category:'grammar',levels:['N5']}]
  const topics=[{id:81,name:'Từ vựng'},{id:24,name:'Ngữ pháp'}],before=JSON.stringify(q)
  const retained=changeQuestionSelection(q,{jlpt_level:'N1'},types,topics)
  assert.equal(retained.question_type,'kanji_reading');assert.equal(retained.jlpt_level,'N1')
  for(const patch of [{topic_id:24},{jlpt_level:'N2'},{jlpt_level:null}]){
    const next=changeQuestionSelection(q,patch,types,topics)
    assert.equal(next.jlpt_level,null);assert.equal(next.question_type,null)
    assert.equal(next.target_ref_id,'keep');assert.deepEqual(next.prompt,q.prompt);assert.deepEqual(next.options,q.options);assert.equal(next.correct_option_position,2)
  }
  assert.equal(JSON.stringify(q),before)
})
test('save feedback rejects an old type/topic mismatch while custom questions remain valid',()=>{
  const group=oneTyped('kanji_reading')
  const types=[{code:'kanji_reading',category:'vocabulary',levels:['N5']}]
  const topics=[{id:group.question.topic_id,name:'Ngữ pháp'}]
  assert.ok(authoring.authoringIssues(group,types,topics).some(issue=>issue.field==='q-0-topic'))
  topics[0].name='Từ vựng'
  assert.equal(authoring.authoringIssues(group,types,topics).length,0)
  group.question={...group.question,jlpt_level:null,question_type:null}
  topics[0].name='Ngữ pháp';assert.equal(authoring.authoringIssues(group,types,topics).length,0)
})
