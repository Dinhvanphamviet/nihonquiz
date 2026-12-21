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
const {prepareCompositionQuestion,compositionParts}=load('composition.ts')
const {compositionSlots,chooseStar,authoringIssues}=load('authoring.ts')
const {simpleText,editSimpleText,contentOptionIssues}=load('simpleText.ts')
const {reorderChoices}=load('authoringOptions.ts')
const text=text=>({type:'text',text}),doc=text=>({blocks:[{type:'text',text}]})
const slots=()=>['a','b','c','d'].map((id,i)=>({type:i===2?'star':'blank',id,...(i===2?{label:'★'}:{})}))
const question=()=>({position:1,topic_id:3,difficulty:1,jlpt_level:'N5',question_type:'sentence_composition',prompt:doc('私は'),target_ref_id:null,is_active:true,correct_option_position:2,options:[1,2].map(position=>({position,presentation:'content',content:doc('語'+position)}))})
const prepare=q=>prepareCompositionQuestion(q,()=>['a','b','c','d'])

test('new composition adds four slots once and missing choices without dropping entered answers',()=>{
  const original=question(),before=JSON.stringify(original),q=prepare(original)
  assert.equal(JSON.stringify(original),before);assert.deepEqual(q.options.slice(0,2),original.options);assert.equal(q.options.length,4)
  assert.equal(q.correct_option_position,2);assert.equal(q.target_ref_id,'c')
  assert.deepEqual(compositionSlots(q.prompt).map(n=>n.type),['blank','blank','star','blank'])
  assert.equal(prepareCompositionQuestion(q,()=>{throw new Error('Must not allocate IDs twice')}),q)
  const noInput=prepare({...question(),prompt:doc('')})
  assert.equal(compositionParts(noInput.prompt).before.blocks[0].text,'')
})
test('seeded root layout splits head/tail and preserves ruby, annotations, IDs and labels',()=>{
  const source={blocks:[{type:'ruby',base:'日本',reading:'にほん'},text('は'),...slots(),text('です。')]},before=JSON.stringify(source)
  const parts=compositionParts(source)
  assert.equal(simpleText(parts.before).text,'日本は');assert.equal(simpleText(parts.after).text,'です。')
  assert.deepEqual(parts.update(parts.before,parts.after),source)
  const edited=parts.update(editSimpleText(parts.before,'日本語は'),editSimpleText(parts.after,'でした。'))
  assert.equal(edited.blocks[0].reading,'にほん');assert.deepEqual(compositionSlots(edited),compositionSlots(source))
  assert.equal(JSON.stringify(source),before)
})
test('single paragraph edits keep its wrapper and slot references',()=>{
  const source={blocks:[{type:'paragraph',custom:'keep',children:[text('はじめ'),...slots(),text('おわり')]}]}
  const parts=compositionParts(source),next=parts.update(doc('前'),doc('後'))
  assert.deepEqual(next,{blocks:[{type:'paragraph',custom:'keep',children:[text('前'),...slots(),text('後')]}]})
})
test('old appended slot paragraph keeps original structure after editing either end',()=>{
  const source={blocks:[text('前'),{type:'paragraph',children:slots()},text('後')]}
  const parts=compositionParts(source)
  assert.deepEqual(parts.update(parts.before,parts.after),source)
  const changed=parts.update(doc('新しい前'),doc('新しい後'))
  assert.deepEqual(changed.blocks[1],source.blocks[1]);assert.equal(changed.blocks[2].text,'新しい後')
})
test('rich surroundings remain intact and unfamiliar/malformed slot layouts are never flattened or auto-replaced',()=>{
  const table={type:'table',children:[{type:'table_row',children:[{type:'table_cell',children:[text('表')]}]}]}
  const source={blocks:[table,{type:'image',asset_version_id:'img'},...slots(),{type:'audio',asset_version_id:'wav'}]}
  const parts=compositionParts(source);assert.deepEqual(parts.update(parts.before,parts.after),source)
  const malformed=[{blocks:slots().slice(0,3)},{blocks:[...slots(),{type:'blank',id:'e'}]},
    {blocks:[slots()[0],text('between'),...slots().slice(1)]},
    {blocks:[{type:'paragraph',children:slots().slice(0,2)},{type:'paragraph',children:slots().slice(2)}]},
    {blocks:[{type:'table',children:[{type:'table_row',children:[{type:'table_cell',children:slots()}]}]}]}]
  for(const prompt of malformed){
    assert.equal(compositionParts(prompt),null)
    assert.equal(prepare({...question(),prompt}).prompt,prompt)
  }
})
test('moving ★ changes only slot kinds/target and removes the old reserved display label',()=>{
  const source={blocks:[text('前'),...slots(),text('後')]},before=JSON.stringify(source)
  for(const slot of compositionSlots(source)){
    const changed=chooseStar(source,slot.id),nodes=compositionSlots(changed)
    assert.deepEqual(nodes.map(n=>n.id),['a','b','c','d'])
    assert.equal(nodes.filter(n=>n.type==='star').length,1);assert.equal(nodes.find(n=>n.type==='star').id,slot.id)
    assert.equal(nodes.some(n=>n.type==='blank'&&n.label==='★'),false)
  }
  assert.equal(JSON.stringify(source),before)
  const stale={blocks:slots().map(n=>({...n,label:'★'}))}
  assert.equal(compositionSlots(chooseStar(stale,'a')).filter(n=>n.type==='blank').some(n=>n.label==='★'),false)
  const custom={blocks:slots().map(n=>n.type==='star'?{...n,label:'keep-note'}:n)}
  assert.equal(compositionSlots(chooseStar(custom,'a'))[2].label,'keep-note')
})
test('extra/rich and numbered choices survive preparation; reordering follows the correct fragment',()=>{
  const original=prepare(question()),extra={position:5,presentation:'content',content:{blocks:[{type:'ruby',base:'語',reading:'ご'}]}}
  const q={...original,options:[...original.options,extra],correct_option_position:5}
  assert.deepEqual(prepare(q),q)
  const moved=reorderChoices(q,[q.options[4],...q.options.slice(0,4)])
  assert.equal(moved.correct_option_position,1);assert.deepEqual(moved.options[0].content,extra.content)
  const numbered={...q,options:[{position:1,presentation:'number_only',content:null}]}
  assert.equal(prepare(numbered),numbered)
})
test('draft allows empty fragments; using the question requires four filled content options',()=>{
  const q=prepare(question())
  assert.deepEqual(contentOptionIssues(q,0,4,false),[])
  assert.deepEqual(contentOptionIssues(q,0,4,true).map(e=>e.field),['q-0-option-2','q-0-option-3'])
  assert.equal(contentOptionIssues(q,0,4,true,'fragment')[0].message,'Hãy nhập lựa chọn 3.')
  const full={...q,options:q.options.map(o=>({...o,content:doc('語'+o.position)}))}
  assert.deepEqual(contentOptionIssues(full,0,4,true),[])
  assert.ok(contentOptionIssues({...full,options:full.options.slice(0,3)},0,4,true).some(e=>e.field==='q-0-options'))
  assert.ok(contentOptionIssues({...full,options:[{position:1,presentation:'number_only',content:null},...full.options.slice(1)]},0,4,true).some(e=>e.field==='q-0-options'))
})
test('existing save validation rejects duplicate IDs, multiple stars and a target outside the actual ★',()=>{
  const q=prepare(question()),group=question=>({instructions:{blocks:[]},stimuli:[],transcript:null,difficulty:null,is_active:true,questions:[question]})
  const types=[{code:'sentence_composition',category:'grammar',levels:['N5']}],topics=[{id:3,name:'Ngữ pháp'}]
  assert.deepEqual(authoringIssues(group(q),types,topics),[])
  assert.ok(authoringIssues(group({...q,target_ref_id:'a'}),types,topics).some(e=>e.field==='q-0-target'))
  assert.ok(authoringIssues(group({...q,prompt:{blocks:slots().map((n,i)=>i===0?{...n,type:'star'}:n)}}),types,topics).some(e=>e.field==='q-0-prompt'))
  assert.ok(authoringIssues(group({...q,prompt:{blocks:slots().map(n=>({...n,id:'same'}))}}),types,topics).some(e=>e.field==='shared'))
})
