const {test}=require('node:test'),assert=require('node:assert/strict')
const fs=require('node:fs'),path=require('node:path'),ts=require('typescript'),cache=new Map()
function load(file){file=path.resolve(__dirname,'../src/renderer/features/bank/model',file);if(cache.has(file))return cache.get(file).exports;const module={exports:{}};cache.set(file,module);const code=ts.transpileModule(fs.readFileSync(file,'utf8'),{compilerOptions:{module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2022}}).outputText;new Function('require','module','exports',code)(name=>name.startsWith('.')?load(path.resolve(path.dirname(file),name+'.ts')):require(name),module,module.exports);return module.exports}
const {hasUnsavedTypeContent,resetUnsavedQuestionType}=load('newQuestionType.ts'),{newGroup}=load('editor.ts')
const doc=text=>({blocks:[{type:'text',text}]})
const selection=()=>({...newGroup(3).questions[0],jlpt_level:'N5',question_type:'grammar_form',difficulty:4})
const type=code=>({code,option_count:['listening_quick','listening_utterance'].includes(code)?3:4})

test('resetting an uncommitted single clears authored/rich data and references without mutating source',()=>{
 const g=newGroup(3);g.instructions=doc('Guide');g.transcript='Transcript';g.difficulty=5;g.is_active=true;g.stimuli=[{position:1,label:'Passage',content:{blocks:[{type:'audio',asset_version_id:'audio'}]}}];g.questions[0]={...g.questions[0],prompt:{blocks:[{type:'ruby',base:'日本',reading:'にほん'},{type:'star',id:'old'}]},target_ref_id:'old',correct_option_position:2,options:[{position:1,presentation:'content',content:{blocks:[{type:'image',asset_version_id:'image'}]}},{position:2,presentation:'content',content:doc('Answer')}]}
 const before=JSON.stringify(g),next=resetUnsavedQuestionType(g,0,selection(),type('grammar_form'))
 assert.equal(hasUnsavedTypeContent(g,0),true);assert.equal(JSON.stringify(g),before)
 assert.deepEqual(next.instructions,{blocks:[]});assert.deepEqual(next.stimuli,[]);assert.equal(next.transcript,null);assert.equal(next.difficulty,null);assert.equal(next.is_active,false)
 const q=next.questions[0];assert.equal(q.topic_id,3);assert.equal(q.difficulty,4);assert.equal(q.question_type,'grammar_form');assert.equal(q.jlpt_level,'N5');assert.equal(q.target_ref_id,null);assert.equal(q.correct_option_position,1);assert.equal(q.options.length,4);assert.deepEqual(q.prompt,doc(''));assert.ok(q.options.every(o=>o.content.blocks[0].text===''))
})
test('reset uses each catalog template, including listening numbered and ordinary content choices',()=>{
 for(const code of ['kanji_reading','sentence_composition','listening_outline','listening_quick','listening_utterance','listening_task']){
  const q=resetUnsavedQuestionType(newGroup(3),0,{...selection(),question_type:code},type(code)).questions[0]
  assert.equal(q.options.length,type(code).option_count)
  assert.ok(q.options.every(o=>o.presentation===(['listening_outline','listening_quick','listening_utterance'].includes(code)?'number_only':'content')))
  assert.equal(q.correct_option_position,1);assert.equal(q.target_ref_id,null)
 }
})
test('resetting one unsaved grouped question keeps other questions and all shared documents intact',()=>{
 const g=newGroup(3);g.questions.push({...selection(),position:2,prompt:doc('Other'),target_ref_id:null});g.instructions=doc('Shared guide');g.transcript='Shared transcript';g.difficulty=3;g.stimuli=[{position:1,label:'Keep',content:doc('Shared passage')}]
 const next=resetUnsavedQuestionType(g,0,selection(),type('grammar_form'))
 assert.equal(next.questions[1],g.questions[1]);assert.equal(next.instructions,g.instructions);assert.equal(next.stimuli,g.stimuli);assert.equal(next.transcript,g.transcript);assert.equal(next.difficulty,g.difficulty)
})
test('confirmation detection ignores empty/default structural slots but catches authored answers/media/shared data',()=>{
 const g=newGroup(3);assert.equal(hasUnsavedTypeContent(g,0),false)
 assert.equal(hasUnsavedTypeContent({...g,questions:[{...g.questions[0],prompt:{blocks:[{type:'star',id:'default'}]}}]},0),false)
 for(const patch of [{prompt:doc('Text')},{prompt:{blocks:[{type:'image',asset_version_id:'img'}]}},{correct_option_position:2},{options:[{position:1,presentation:'content',content:doc('Answer')}]}])assert.equal(hasUnsavedTypeContent({...g,questions:[{...g.questions[0],...patch}]},0),true)
 for(const patch of [{instructions:doc('Guide')},{transcript:'Recording text'},{stimuli:[{position:1,label:null,content:doc('')}]}])assert.equal(hasUnsavedTypeContent({...g,...patch},0),true)
})
