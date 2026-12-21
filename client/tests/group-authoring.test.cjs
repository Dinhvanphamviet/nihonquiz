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
const {managedText,addLinkedBlank,replaceStimulusContent,commonClassification,applyCommonClassification,groupQuestionIssues,groupMaterialIssues}=load('groupAuthoring.ts')
const {simpleText,editSimpleText}=load('simpleText.ts')
const {authoringIssues}=load('authoring.ts')
const {authoringMode,prepareIndividualSave}=load('authoringMode.ts')
const doc=text=>({blocks:[{type:'text',text}]})
const type={code:'text_grammar',category:'grammar',selection_unit:'group',option_count:4,levels:['N5','N1']}
const question=()=>({position:1,topic_id:2,difficulty:3,jlpt_level:'N5',question_type:'text_grammar',prompt:doc(''),target_ref_id:null,is_active:false,correct_option_position:2,options:[1,2,3,4].map(position=>({position,presentation:'content',content:doc('答'+position)}))})
const group=()=>({instructions:doc(''),transcript:null,difficulty:2,is_active:false,stimuli:[{position:1,label:'本文',content:doc('日本語を勉強します。')}],questions:[question()]})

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
test('linked blanks reuse unbound questions and append a fresh catalog question without copying answers or IDs',()=>{
  const original=group(),before=JSON.stringify(original)
  const first=addLinkedBlank(original,0,3,3,'gap-1',type)
  assert.equal(first.questionIndex,0);assert.equal(first.group.questions.length,1);assert.equal(first.group.questions[0].target_ref_id,'gap-1')
  assert.equal(first.group.questions[0].correct_option_position,2)
  const second=addLinkedBlank(first.group,0,0,0,'gap-2',type)
  assert.equal(second.questionIndex,1);assert.equal(second.group.questions.length,2)
  const fresh=second.group.questions[1]
  assert.equal(fresh.question_type,'text_grammar');assert.equal(fresh.jlpt_level,'N5');assert.equal(fresh.topic_id,2);assert.equal(fresh.position,2)
  assert.equal(fresh.target_ref_id,'gap-2');assert.equal(fresh.correct_option_position,1);assert.equal(fresh.options.length,4)
  assert.ok(fresh.options.every(o=>o.presentation==='content'&&simpleText(o.content).text===''))
  assert.equal(simpleText(fresh.prompt).text,'');assert.deepEqual(second.group.questions[0],first.group.questions[0])
  assert.equal(JSON.stringify(original),before)
})
test('linked blanks reject duplicate IDs in any document and refuse non-cloze/complex input without mutation',()=>{
  const original=group();original.instructions={blocks:[{type:'marked_text',id:'taken',text:'test',underline:true}]}
  assert.equal(addLinkedBlank(original,0,0,0,'taken',type),null)
  original.questions[0].options[0].content={blocks:[{type:'blank',id:'option-id'}]}
  assert.equal(addLinkedBlank(original,0,0,0,'option-id',type),null)
  original.questions[0].question_type='reading_short'
  assert.equal(addLinkedBlank(original,0,0,0,'fresh',type),null)
})
test('removing a blank clears only its target, preserves all questions/choices and can be saved as a draft',()=>{
  const first=addLinkedBlank(group(),0,0,0,'gap-1',type).group
  const second=addLinkedBlank(first,0,0,0,'gap-2',type).group
  const retained=second.stimuli[0].content.blocks.filter(n=>n.type!=='blank'||n.id!=='gap-1')
  const next=replaceStimulusContent(second,0,{blocks:retained})
  assert.equal(next.questions[0].target_ref_id,null);assert.equal(next.questions[1].target_ref_id,'gap-2')
  assert.equal(next.questions[0].options,second.questions[0].options);assert.equal(second.questions[0].target_ref_id,'gap-1')
  assert.deepEqual(authoringIssues(next,[type]),[])
  assert.ok(authoringIssues({...next,is_active:true,questions:next.questions.map(q=>({...q,is_active:true}))},[type]).some(i=>i.field==='q-0-target'))
})
test('common classification changes metadata only and detects heterogeneous legacy groups',()=>{
  const original=group();original.questions.push({...question(),position:2,target_ref_id:'existing'})
  assert.equal(commonClassification(original),true)
  const next=applyCommonClassification(original,{...original.questions[0],topic_id:4,question_type:'reading_integrated',jlpt_level:'N1'})
  for(let i=0;i<2;i++){
    assert.equal(next.questions[i].topic_id,4);assert.equal(next.questions[i].question_type,'reading_integrated');assert.equal(next.questions[i].jlpt_level,'N1')
    assert.equal(next.questions[i].options,original.questions[i].options);assert.equal(next.questions[i].prompt,original.questions[i].prompt)
    assert.equal(next.questions[i].target_ref_id,original.questions[i].target_ref_id);assert.equal(next.questions[i].difficulty,3)
  }
  assert.equal(original.questions[0].question_type,'text_grammar')
  assert.equal(commonClassification({...original,questions:[original.questions[0],{...original.questions[1],jlpt_level:'N1'}]}),false)
  const pending=applyCommonClassification(original,{...question(),topic_id:3,jlpt_level:null,question_type:null})
  assert.ok(pending.questions.every(q=>q.question_type===null&&q.jlpt_level===null))
})
test('drafts allow unfinished inputs; using a reading group requires meaningful material, questions and complete choices',()=>{
  const reading={...type,code:'reading_integrated',category:'reading'},original=group()
  original.questions[0].question_type=reading.code;original.questions[0].options[1].content=doc(' ')
  assert.deepEqual(groupQuestionIssues(original.questions[0],0,reading,false),[])
  const issues=groupQuestionIssues(original.questions[0],0,reading,true)
  assert.ok(issues.some(i=>i.field==='q-0-prompt'));assert.ok(issues.some(i=>i.field==='q-0-option-1'))
  assert.deepEqual(groupMaterialIssues(original,reading),[])
  const active={...original,is_active:true,difficulty:null,stimuli:[original.stimuli[0],{position:2,label:'B',content:doc(' ')}]}
  assert.deepEqual(groupMaterialIssues(active,reading).map(i=>i.field),['group-difficulty','shared'])
  active.difficulty=1;active.stimuli[1].content={blocks:[{type:'image',asset_version_id:'picture'}]}
  assert.deepEqual(groupMaterialIssues(active,reading),[])
})
test('listening numbered answers need no text, while content answers and catalog counts are checked',()=>{
  const listening={...type,code:'listening_quick',category:'listening',option_count:3},q={...question(),question_type:'listening_quick',options:[1,2,3].map(position=>({position,presentation:'number_only',content:null}))}
  assert.deepEqual(groupQuestionIssues(q,0,listening,true),[])
  assert.equal(groupQuestionIssues({...q,options:q.options.slice(0,2)},0,listening,true)[0].field,'q-0-options')
  const active={...group(),is_active:true,stimuli:[],questions:[{...q,is_active:true}]}
  assert.ok(authoringIssues(active,[listening]).some(i=>i.message.includes('âm thanh')))
  active.stimuli=[{position:1,label:null,content:{blocks:[{type:'audio',asset_version_id:'recording'}]}}]
  assert.deepEqual(authoringIssues(active,[listening]),[])
})

test('individual listening saves one question and derives aggregate difficulty without changing catalog/content',()=>{
  const listening={...type,code:'listening_task',category:'listening'},original={...group(),difficulty:null}
  original.questions[0].question_type='listening_task'
  const before=JSON.stringify(original),next=prepareIndividualSave(original,listening)
  assert.equal(authoringMode(original,listening),'single');assert.equal(next.difficulty,3)
  assert.equal(next.questions,original.questions);assert.equal(next.stimuli,original.stimuli)
  assert.equal(JSON.stringify(original),before);assert.equal(next.questions[0].question_type,'listening_task')
})
test('legacy listening groups retain explicit difficulty, shared audio and all questions',()=>{
  const listening={...type,code:'listening_integrated',category:'listening'},original=group()
  original.stimuli=[{position:1,label:'Shared',content:{blocks:[{type:'audio',asset_version_id:'recording'}]}}]
  assert.equal(prepareIndividualSave(original,listening),original)
  original.questions.push({...question(),position:2})
  original.difficulty=null
  assert.equal(authoringMode(original,listening),'group')
  assert.equal(prepareIndividualSave(original,listening),original)
  assert.equal(prepareIndividualSave(group(),type).difficulty,2)
})

test('all 21 authoring defaults distinguish shared context from multiple questions without changing exam catalog',()=>{
  const {authoringPolicies}=load('authoringPolicy.ts')
  const codes=Object.keys(authoringPolicies),original=group()
  assert.equal(codes.length,21)
  for(const code of codes){
    const catalog={...type,code},before=JSON.stringify(catalog)
    assert.equal(authoringMode(original,catalog),['text_grammar','reading_medium','reading_long','reading_information','listening_integrated'].includes(code)?'group':'single',code)
    assert.equal(JSON.stringify(catalog),before)
    assert.equal(authoringMode({...original,questions:[original.questions[0],{...question(),position:2}]},catalog),'group',code)
  }
  assert.equal(authoringMode(original,undefined,'group'),'group','pending classification retains the previous form')
  assert.equal(authoringMode(original,undefined),'single')
})
