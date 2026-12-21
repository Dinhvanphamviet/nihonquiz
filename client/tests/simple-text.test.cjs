const {test}=require('node:test'),assert=require('node:assert/strict')
const fs=require('node:fs'),path=require('node:path'),ts=require('typescript')
const moduleSource=ts.transpileModule(fs.readFileSync(path.join(__dirname,'../src/renderer/features/bank/model/simpleText.ts'),'utf8'),{compilerOptions:{module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2022}}).outputText
const loaded={exports:{}};new Function('module','exports',moduleSource)(loaded,loaded.exports)
const {simpleText,editSimpleText,annotateSimpleText,removeSimpleAnnotation,prepareTextQuestion,ordinaryTextIssues}=loaded.exports
const text=value=>({type:'text',text:value}),doc=value=>({blocks:[text(value)]})
const question=()=>({position:1,topic_id:1,difficulty:1,jlpt_level:'N5',question_type:'kanji_reading',prompt:doc('学校'),target_ref_id:null,is_active:true,correct_option_position:2,options:[1,2].map(position=>({position,presentation:'content',content:doc('答'+position)}))})

test('flat and paragraph text edits keep reference IDs, ruby readings and container metadata',()=>{
  const source={blocks:[{type:'paragraph',custom:'keep',children:[text('A '),{type:'marked_text',id:'word',text:'学校',label:'問',underline:true},text(' '),{type:'ruby',base:'日本',reading:'にほん'}]}]},before=JSON.stringify(source)
  assert.equal(editSimpleText(source,'A 学校 日本'),source)
  const changed=editSimpleText(source,'A 学大校 日本')
  assert.equal(simpleText(changed).text,'A 学大校 日本')
  assert.deepEqual(changed.blocks[0].children.find(n=>n.type==='marked_text'),{type:'marked_text',id:'word',text:'学大校',label:'問',underline:true})
  assert.equal(editSimpleText(source,'A 大学校 日本').blocks[0].children.find(n=>n.type==='marked_text').text,'学校','inserting beside a mark does not extend the marked word')
  assert.equal(changed.blocks[0].custom,'keep');assert.equal(changed.blocks[0].children.at(-1).reading,'にほん')
  assert.equal(JSON.stringify(source),before)
})
test('all contiguous edits across text, marked text and ruby round-trip without duplicate IDs',()=>{
  const source={blocks:[text('ab'),{type:'marked_text',id:'word',text:'学校',underline:true},text('cd'),{type:'ruby',base:'日本',reading:'にほん'},text('ef')]}
  const original=simpleText(source).text
  for(let start=0;start<=original.length;start++)for(let end=start;end<=original.length;end++)for(const insert of ['', 'X','漢字','\n']){
    const value=original.slice(0,start)+insert+original.slice(end),changed=editSimpleText(source,value)
    assert.equal(simpleText(changed).text,value,JSON.stringify({start,end,insert}))
    const ids=simpleText(changed).spans.flatMap(s=>'id'in s.node?[s.node.id]:[])
    assert.equal(ids.length,new Set(ids).size)
  }
})
test('typing stays compact and newlines remain explicit content nodes',()=>{
  let value=doc('')
  for(let i=1;i<=100;i++)value=editSimpleText(value,'a'.repeat(i))
  assert.equal(value.blocks.length,1)
  const multiline=editSimpleText(value,'Hello\n学校')
  assert.ok(multiline.blocks.some(node=>node.type==='line_break'))
  assert.equal(simpleText(multiline).text,'Hello\n学校')
})
test('mark/blank tools preserve text and IDs, reject overlaps and unsafe Unicode boundaries',()=>{
  const marked=annotateSimpleText(doc('学校へ行く'),0,2,'marked_text','word')
  assert.equal(simpleText(marked).text,'学校へ行く');assert.equal(marked.blocks[0].id,'word')
  assert.equal(annotateSimpleText(marked,0,1,'marked_text','other'),null)
  assert.equal(annotateSimpleText(marked,2,2,'blank','word'),null)
  const blank=annotateSimpleText(marked,2,2,'blank','gap')
  assert.equal(simpleText(blank).text,'学校（　）へ行く')
  const unmarked=removeSimpleAnnotation(blank,'word')
  assert.equal(simpleText(unmarked).text,'学校（　）へ行く')
  assert.equal(simpleText(removeSimpleAnnotation(unmarked,'gap')).text,'学校へ行く')
  assert.equal(annotateSimpleText(doc('😀語'),1,2,'marked_text','bad'),null)
  assert.equal(annotateSimpleText(doc('abc'),0.5,2,'marked_text','bad'),null)
})
test('editing a blank removes the whole token and keeps surrounding words',()=>{
  const source={blocks:[text('A'),{type:'blank',id:'gap'},text('B')]}
  const changed=editSimpleText(source,'A（）B')
  assert.equal(simpleText(changed).text,'AB');assert.equal(changed.blocks.some(n=>'id'in n),false)
})
test('rich documents and empty legacy annotations fall back without flattening',()=>{
  for(const source of [{blocks:[{type:'image',asset_version_id:'image'},text('Keep')]},{blocks:[{type:'paragraph',children:[text('A')]},{type:'paragraph',children:[text('B')]}]},{blocks:[{type:'marked_text',id:'empty',text:'',label:'Keep'}]}]){
    const before=JSON.stringify(source)
    assert.equal(simpleText(source),null);assert.equal(editSimpleText(source,'changed'),null)
    assert.equal(JSON.stringify(source),before)
  }
})
test('missing options are added safely; extras and spoken choices are never discarded',()=>{
  const source=question(),before=JSON.stringify(source),prepared=prepareTextQuestion(source,4)
  assert.equal(prepared.options.length,4);assert.deepEqual(prepared.options.slice(0,2),source.options);assert.equal(prepared.correct_option_position,2)
  assert.equal(prepareTextQuestion({...source,options:[...prepared.options,{position:5,presentation:'content',content:doc('Keep')}]},4).options.length,5)
  const spoken={...source,options:[{position:1,presentation:'number_only',content:null}]}
  assert.equal(prepareTextQuestion(spoken,4),spoken);assert.equal(prepareTextQuestion(source),source)
  assert.equal(JSON.stringify(source),before)
})
test('draft accepts incomplete content; publish points to each missing input',()=>{
  const source=prepareTextQuestion({...question(),prompt:doc(' ')},4)
  assert.deepEqual(ordinaryTextIssues(source,0,4,false),[])
  const fields=ordinaryTextIssues(source,0,4,true).map(issue=>issue.field)
  assert.deepEqual(fields,['q-0-prompt','q-0-option-2','q-0-option-3'])
  const spoken={...question(),options:[{position:1,presentation:'number_only',content:null}]}
  assert.ok(ordinaryTextIssues(spoken,0,4,true).some(issue=>issue.field==='q-0-options'))
})
