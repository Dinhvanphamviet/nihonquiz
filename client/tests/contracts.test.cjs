const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const ts = require('typescript')

/* Chạy helper TypeScript thực tế; không thêm framework test hoặc thư viện runtime. */
const source = fs.readFileSync(path.join(__dirname, '../src/shared/validation.ts'), 'utf8')
const compiled = ts.transpileModule(source, { compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 } }).outputText
const helpers = { exports: {} }
new Function('exports', 'module', compiled)(helpers.exports, helpers)
const { isSafeInteger, normalizePagination, normalizeCursorPage } = helpers.exports

assert.equal(isSafeInteger(Number.MAX_SAFE_INTEGER), true)
for (const value of [Number.MAX_SAFE_INTEGER + 1, NaN, Infinity, -1, 1.5, null, true, '1']) {
  assert.equal(isSafeInteger(value), false)
}
assert.deepEqual(normalizePagination({}), { ok: true, value: { limit: 20, offset: 0 } })
assert.deepEqual(normalizePagination({ limit: 100, offset: Number.MAX_SAFE_INTEGER }), { ok: true, value: { limit: 100, offset: Number.MAX_SAFE_INTEGER } })
for (const limit of [0, -1, 101, null, false, '20', 1.5]) assert.equal(normalizePagination({ limit }).ok, false)
for (const offset of [-1, null, false, '0', Number.MAX_SAFE_INTEGER + 1]) assert.equal(normalizePagination({ offset }).ok, false)
assert.deepEqual(normalizeCursorPage({}, 5, 10), { ok: true, value: { cursor: 0, limit: 5 } })
assert.deepEqual(normalizeCursorPage({}, 100, 100), { ok: true, value: { cursor: 0, limit: 100 } })
assert.equal(normalizeCursorPage({ limit: 11 }, 5, 10).ok, false)
assert.equal(normalizeCursorPage({ cursor: null }, 100, 100).ok, false)
assert.equal(normalizeCursorPage({}, 11, 10).ok, false)

/* Đối chiếu tên API/lỗi giữa tài liệu, header C và TypeScript để phát hiện lệch contract. */
const repoRoot = path.resolve(__dirname, '../..')
const readRepo = file => fs.readFileSync(path.join(repoRoot, file), 'utf8')
const namesOfInterface = (source, name) => {
  const file = ts.createSourceFile('contract.ts', source, ts.ScriptTarget.Latest, true)
  const declaration = file.statements.find(node => ts.isInterfaceDeclaration(node) && node.name.text === name)
  assert.ok(declaration, name)
  return declaration.members.map(member => member.name.getText(file)).sort()
}
const protocol = readRepo('client/src/shared/protocol.ts')
const baseHeader = readRepo('server/include/protocol.h').split('#define NQ_ACTIONS(X)')[1].split('typedef enum')[0]
const bankHeader = readRepo('server/include/question_bank.h').split('#define NQ_BANK_ACTIONS(X)')[1].split('#define NQ_BANK_HANDLER_DECL')[0]
const allActions = [...baseHeader.matchAll(/X\(([A-Z_]+)\)/g)].map(match => match[1]).sort()
const bankActions = [...bankHeader.matchAll(/X\((BANK_[A-Z_]+),/g)].map(match => match[1]).sort()
assert.equal(allActions.length, 42)
assert.equal(new Set(allActions).size, 42)
assert.equal(allActions.filter(name => !name.startsWith('BANK_')).length, 29)
assert.equal(bankActions.length, 13)
assert.deepEqual(namesOfInterface(protocol, 'RequestPayloads'), allActions)
assert.deepEqual(namesOfInterface(protocol, 'ResponsePayloads'), allActions)
assert.deepEqual(allActions.filter(name => name.startsWith('BANK_')), bankActions)
assert.equal(allActions.includes('BANK_CREATE_TOPIC'), false)
assert.equal(allActions.includes('BANK_UPDATE_TOPIC'), false)
const defaults = readRepo('server/src/common/models.c').split('const BankUploadLimits NQ_BANK_UPLOAD_DEFAULT_LIMITS = {')[1].split('};')[0]
const maximumFileBytes = Number(defaults.match(/maximum_file_bytes = INT64_C\((\d+)\)/)[1])
assert.equal(maximumFileBytes, 100 * 1024 * 1024)
assert.equal(Number(protocol.match(/export const DEFAULT_BANK_MAX_FILE_BYTES = (\d+)/)[1]), maximumFileBytes)
assert.match(defaults, /idle_timeout_seconds = 120/)
assert.match(defaults, /maximum_uploads = 2/)
const eventHeader = readRepo('server/include/events.h').split('typedef enum {')[1].split('} EventType')[0]
const events = [...eventHeader.matchAll(/EVENT_([A-Z_]+)/g)].map(match => match[1]).sort()
assert.equal(events.length, 8)
assert.deepEqual(namesOfInterface(protocol, 'EventPayloads'), events)
const protocolDoc = readRepo('docs/protocol.md')
const documentedTypes = [...protocolDoc.matchAll(/```(?:typescript|ts)\r?\n([\s\S]*?)```/g)].map(match => match[1]).join('\n')
assert.deepEqual(namesOfInterface(documentedTypes, 'ResponsePayloads'), allActions)
const documented = [...protocolDoc.matchAll(/^\| `?([A-Z_]+)`? \|/gm)].map(match => match[1])
assert.deepEqual(documented.filter(name => allActions.includes(name)).sort(), allActions)
const planActions = [...readRepo('docs/implementation-plan.md').matchAll(/^\| ([A-Z_]+) \| handle_[a-z_]+ \|/gm)].map(match => match[1]).sort()
assert.deepEqual(planActions, allActions)
const errorsHeader = readRepo('server/include/errors.h').split('#define APP_ERROR_CODES(X)')[1].split('typedef enum')[0]
const errorCodes = [...errorsHeader.matchAll(/X\(([A-Z_]+)\)/g)].map(match => match[1]).sort()
const errorSource = readRepo('client/src/shared/errors.ts')
const sharedErrorCodes = [...errorSource.split('export const ERROR_CODES = [')[1].split('] as const')[0].matchAll(/"([A-Z_]+)"/g)].map(match => match[1]).sort()
assert.deepEqual(errorCodes, sharedErrorCodes)
const errorTable = protocolDoc.split('## 9. Mã lỗi')[1].split('## 10.')[0]
assert.deepEqual([...errorTable.matchAll(/^\| `([A-Z_]+)` \|/gm)].map(match => match[1]).sort(), errorCodes)
const channelSource = ts.createSourceFile('channels.ts', readRepo('client/src/shared/channels.ts'), ts.ScriptTarget.Latest, true)
const channelNames = []
const visitChannels = node => {
  if (ts.isPropertyAssignment(node) && ts.isStringLiteral(node.initializer)) channelNames.push(node.initializer.text)
  ts.forEachChild(node, visitChannels)
}
visitChannels(channelSource)
assert.equal(channelNames.length, new Set(channelNames).size)
console.log('Contracts aligned: 42 planned actions, 30 errors, 8 events, unique IPC channels')
console.log('T01 client contracts: type checks and validation OK')
