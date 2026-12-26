const {test}=require('node:test'),assert=require('node:assert/strict')
const fs=require('node:fs'),path=require('node:path'),ts=require('typescript')
const cache=new Map()
function load(file){
  file=path.resolve(__dirname,'../src/renderer/features/bank/model',file)
  if(cache.has(file))return cache.get(file).exports
  const module={exports:{}};cache.set(file,module)
  const source=ts.transpileModule(fs.readFileSync(file,'utf8'),{compilerOptions:{module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2022}}).outputText
  new Function('require','module','exports',source)(name=>name.startsWith('.')?load(path.resolve(path.dirname(file),name+'.ts')):require(name),module,module.exports)
  return module.exports
}
const {managedText,addLinkedBlank,replaceStimulusContent,questionIssues,materialIssues}=load('questionAuthoring.ts')
const {simpleText,editSimpleText}=load('simpleText.ts')
const {authoringIssues}=load('authoring.ts')
const doc=text=>({blocks:[{type:'text',text}]})
const type={code:'text_grammar',category:'grammar',option_count:4,levels:['N5','N1']}
const question=()=>({position:1,topic_id:2,difficulty:3,jlpt_level:'N5',question_type:'text_grammar',prompt:doc(''),target_ref_id:null,is_active:false,correct_option_position:2,options:[1,2,3,4].map(position=>({position,presentation:'content',content:doc('答'+position)}))})
const entry=()=>({instructions:doc(''),transcript:null,difficulty:2,is_active:false,stimuli:[{position:1,label:'本文',content:doc('日本語を勉強します。')}],question:question()})

test('managed text edits preserve paragraph metadata, ruby reading and exact attachment nodes/order',()=>{
  const image={type:'image',asset_version_id:'image'},audio={type:'audio',asset_version_id:'audio'},table={type:'table',children:[]}
  const source={blocks:[image,{type:'paragraph',align:'left',children:[{type:'ruby',base:'日本',reading:'にほん'},{type:'text',text:'へ'}]},audio,table]},before=JSON.stringify(source)
  const projected=managedText(source),next=projected.update(editSimpleText(projected.text,'日本へ行く'))
  assert.equal(simpleText(next.blocks.length?{blocks:[next.blocks[1]]}:doc('')).text,'日本へ行く')
  assert.equal(next.blocks[0],image);assert.equal(next.blocks[2],audio);assert.equal(next.blocks[3],table)
  assert.equal(next.blocks[1].align,'left');assert.equal(next.blocks[1].children[0].reading,'にほん')
  assert.equal(JSON.stringify(source),before)
})
test('empty text beside media can be typed; split runs and complex legacy structures require lossless fallback',()=>{
  const image={type:'image',asset_version_id:'image'},source={blocks:[image]}
  assert.deepEqual(managedText(source).update(doc('説明')),{blocks:[...doc('説明').blocks,image]})
  assert.equal(managedText({blocks:[...doc('before').blocks,image,...doc('after').blocks]}),null)
  assert.equal(managedText({blocks:[{type:'paragraph',children:[{type:'paragraph',children:doc('nested').blocks}]}]}),null)
})
test('a blank binds only to the current question and preserves its choices',()=>{
  const original=entry(), before=JSON.stringify(original)
  const next=addLinkedBlank(original,0,3,3,'gap-1')
  assert.equal(next.question.target_ref_id,'gap-1')
  assert.equal(next.question.options,original.question.options)
  assert.equal(addLinkedBlank(next,0,0,0,'gap-2'),null)
  assert.equal(JSON.stringify(original),before)
})
test('linked blanks reject duplicate IDs in any document and refuse non-cloze/complex input without mutation',()=>{
  const original=entry();original.instructions={blocks:[{type:'marked_text',id:'taken',text:'test',underline:true}]}
  assert.equal(addLinkedBlank(original,0,0,0,'taken'),null)
  original.question.options[0].content={blocks:[{type:'blank',id:'option-id'}]}
  assert.equal(addLinkedBlank(original,0,0,0,'option-id'),null)
  original.question.question_type='reading_short'
  assert.equal(addLinkedBlank(original,0,0,0,'fresh'),null)
})
test('removing a blank clears the question target and preserves choices',()=>{
  const first=addLinkedBlank(entry(),0,0,0,'gap-1')
  const next=replaceStimulusContent(first,0,doc('plain'))
  assert.equal(next.question.target_ref_id,null)
  assert.equal(next.question.options,first.question.options)
  assert.equal(first.question.target_ref_id,'gap-1')
  assert.deepEqual(authoringIssues(next,[type]),[])
})
test('drafts allow unfinished inputs; using a reading question requires meaningful material, a prompt and complete choices',()=>{
  const reading={...type,code:'reading_integrated',category:'reading'},original=entry()
  original.question.question_type=reading.code;original.question.options[1].content=doc(' ')
  assert.deepEqual(questionIssues(original.question,0,reading,false),[])
  const issues=questionIssues(original.question,0,reading,true)
  assert.ok(issues.some(i=>i.field==='q-0-prompt'));assert.ok(issues.some(i=>i.field==='q-0-option-1'))
  assert.deepEqual(materialIssues(original,reading),[])
  const active={...original,is_active:true,difficulty:null,stimuli:[original.stimuli[0],{position:2,label:'B',content:doc(' ')}]}
  assert.deepEqual(materialIssues(active,reading).map(i=>i.field),['shared'])
  active.difficulty=1;active.stimuli[1].content={blocks:[{type:'image',asset_version_id:'picture'}]}
  assert.deepEqual(materialIssues(active,reading),[])
})
test('listening numbered answers need no text, while content answers and catalog counts are checked',()=>{
  const listening={...type,code:'listening_quick',category:'listening',option_count:3},q={...question(),question_type:'listening_quick',options:[1,2,3].map(position=>({position,presentation:'number_only',content:null}))}
  assert.deepEqual(questionIssues(q,0,listening,true),[])
  assert.equal(questionIssues({...q,options:q.options.slice(0,2)},0,listening,true)[0].field,'q-0-options')
  const active={...entry(),is_active:true,stimuli:[],question:{...q,is_active:true}}
  assert.ok(authoringIssues(active,[listening]).some(i=>i.message.includes('âm thanh')))
  active.stimuli=[{position:1,label:null,content:{blocks:[{type:'audio',asset_version_id:'recording'}]}}]
  assert.deepEqual(authoringIssues(active,[listening]),[])
})

