const {test}=require('node:test'),assert=require('node:assert/strict')
const fs=require('node:fs'),path=require('node:path'),ts=require('typescript'),React=require('react'),{renderToStaticMarkup}=require('react-dom/server')
function source(file,local){const module={exports:{}};const code=ts.transpileModule(fs.readFileSync(path.join(__dirname,'../src/renderer/features/bank',file),'utf8'),{compilerOptions:{module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2022,jsx:ts.JsxEmit.ReactJSX}}).outputText;new Function('require','module','exports',code)(local,module,module.exports);return module.exports}
const model=source('model/simpleText.ts',require)
const editorModel=source('model/editor.ts',()=>({}))
const {ContentView,ContentEditor}=source('components/contentEditor.tsx',name=>{
 if(name==='react'||name==='react/jsx-runtime'||name==='lucide-react')return require(name)
 if(name==='../model/editor')return editorModel
 if(name==='@/components/ui/button')return {Button:({children,...props})=>React.createElement('button',{'aria-label':props['aria-label']},children)}
 if(name==='./editorSelect')return {EditorSelect:({label,options})=>React.createElement('select',{'aria-label':label},options.map(o=>React.createElement('option',{key:o.value,value:o.value},o.label)))}
 return {}
})
const {QuestionPreview}=source('components/questionPreview.tsx',name=>name==='./contentEditor'?{ContentView}:require(name))
const text=text=>({type:'text',text}),doc=text=>({blocks:[{type:'text',text}]})
const slots=()=>['a','b','c','d'].map((id,i)=>({type:i===2?'star':'blank',id}))
const render=(document,composition=false)=>renderToStaticMarkup(React.createElement(ContentView,{document,composition}))

test('compact content input has no furigana actions, while legacy editor cannot create new ruby nodes',()=>{
 const props={value:doc('学校'),label:'Content',onPick(){},onChange(){},compact:true}
 const compact=renderToStaticMarkup(React.createElement(ContentEditor,props))
 assert.doesNotMatch(compact,/Thêm cách đọc|Cách đọc mới|Chú thích cách đọc/)
 const source={blocks:[{type:'ruby',base:'日本',reading:'にほん'}]},before=JSON.stringify(source)
 const legacy=renderToStaticMarkup(React.createElement(ContentEditor,{...props,value:source}))
 assert.doesNotMatch(legacy,/value="ruby"|Cách đọc|にほん/)
 assert.match(legacy,/日本/);assert.equal(JSON.stringify(source),before)
})
test('editing legacy ruby base preserves stored reading and reference IDs without exposing new reading tools',()=>{
 const original={blocks:[{type:'paragraph',children:[{type:'ruby',base:'日本',reading:'にほん'},text('は'),{type:'marked_text',id:'word',text:'学校',underline:true}]}]},before=JSON.stringify(original)
 const next=model.editSimpleText(original,'日本語は学校')
 assert.equal(next.blocks[0].children[0].reading,'にほん')
 assert.deepEqual(next.blocks[0].children.at(-1),original.blocks[0].children.at(-1))
 assert.equal(model.simpleText(next).text,'日本語は学校');assert.equal(JSON.stringify(original),before)
})
test('preview displays legacy ruby as plain base text without changing stored content',()=>{
 const original={blocks:[{type:'ruby',base:'図書館',reading:'としょかん'},text('へ') ]},before=JSON.stringify(original)
 const html=render(original)
 assert.match(html,/図書館/);assert.doesNotMatch(html,/<ruby|<rt|としょかん/);assert.equal(JSON.stringify(original),before)
})
test('composition renders a slots-only paragraph inline while preserving explicit breaks and tables',()=>{
  const prompt={blocks:[text('前'),{type:'paragraph',children:slots()},text('後'),{type:'line_break'},{type:'table',children:[{type:'table_row',children:[{type:'table_cell',children:[text('表')]}]}]}]},before=JSON.stringify(prompt)
  const inline=render(prompt,true),normal=render(prompt)
  assert.match(inline,/<span class="whitespace-nowrap" data-slot="composition-slots">/)
  assert.doesNotMatch(inline,/<div class="my-1 whitespace-pre-wrap">/)
  assert.match(normal,/<div class="my-1 whitespace-pre-wrap">/)
  assert.match(inline,/<br\/?\s*>/);assert.match(inline,/<table/);assert.match(inline,/<td/)
  assert.equal(JSON.stringify(prompt),before)
  const paragraphs={blocks:[{type:'paragraph',children:[text('Paragraph one')]},{type:'paragraph',children:[text('Paragraph two')]}]}
  assert.equal((render(paragraphs,true).match(/my-1 whitespace-pre-wrap/g)||[]).length,2,'authored paragraphs are preserved')
})
test('QuestionPreview uses inline slots only for composition prompts; options/materials keep document layout',()=>{
  const prompt={blocks:[text('前'),{type:'paragraph',children:slots()},text('後')]}
  const question={prompt,question_type:'sentence_composition',options:[{position:1,presentation:'content',content:{blocks:[{type:'paragraph',children:[text('Choice')]}]}}]}
  const group={instructions:{blocks:[]},stimuli:[],transcript:'PRIVATE',question:question}
  const renderGroup=group=>renderToStaticMarkup(React.createElement(QuestionPreview,{entry:group,index:0}))
  const html=renderGroup(group)
  assert.match(html,/data-slot="composition-slots"/);assert.match(html,/<div class="my-1 whitespace-pre-wrap"><span>Choice/);assert.doesNotMatch(html,/PRIVATE/)
  assert.doesNotMatch(renderGroup({...group,question:{...question,question_type:'text_grammar'}}),/data-slot="composition-slots"/)
})
