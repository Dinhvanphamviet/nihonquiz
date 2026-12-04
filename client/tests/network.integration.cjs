const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const { rootCertificates } = require('node:tls')
const ts = require('typescript')

const modules = new Map()
function load(file) {
  file = path.resolve(file)
  if (modules.has(file)) return modules.get(file).exports
  const module = { exports: {} }; modules.set(file, module)
  const source = ts.transpileModule(fs.readFileSync(file, 'utf8'), {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
  }).outputText
  const localRequire = name => name.startsWith('.') ? load(path.resolve(path.dirname(file), `${name}.ts`)) : require(name)
  new Function('exports', 'require', 'module', source)(module.exports, localRequire, module)
  return module.exports
}

async function run() {
  const { loadConnectionConfig } = load(path.join(__dirname, '../src/main/config.ts'))
  const { TcpClient } = load(path.join(__dirname, '../src/main/network/tcp-client.ts'))
  const config = loadConnectionConfig(process.env, path.join(__dirname, '../.env'))
  assert.ok(config, 'Configure client/.env or the NIHONQUIZ environment variables')
  const client = new TcpClient({ client_name: 'T05 integration', client_version: '1' })
  try {
    const hello = await client.connectTransport(config)
    assert.equal(hello.protocol_version, 1); assert.equal(client.state, 'connected')
    const requests = Array.from({ length: 20 }, () => client.sendRequest('PING', {}))
    assert.deepEqual(await Promise.all(requests), Array.from({ length: 20 }, () => ({})))
    await assert.rejects(client.sendRequest('GET_PROFILE', {}), { code: 'AUTH_REQUIRED', outcomeUnknown: false })
    assert.deepEqual(await client.sendRequest('PING', {}), {})
    client.disconnectTransport()
    assert.equal(client.state, 'disconnected')
    await client.connectTransport(config)
    assert.deepEqual(await client.sendRequest('PING', {}), {})
    client.disconnectTransport()
    await assert.rejects(client.connectTransport({ ...config, serverName: 'wrong.nihonquiz.invalid' }), { code: 'TLS_ERROR' })
    assert.equal(client.state, 'disconnected')
    await assert.rejects(client.connectTransport({ ...config, ca: Buffer.from(rootCertificates[0]) }), { code: 'TLS_ERROR' })
    assert.equal(client.state, 'disconnected')
    console.log(`T05 ${process.versions.electron ? 'Electron Main' : 'Node'} → C: verified TLS, HELLO, concurrent PING, auth errors, disconnect/new connection, wrong CA/hostname OK`)
  } finally { client.dispose() }
}

if (process.versions.electron && !process.env.ELECTRON_RUN_AS_NODE) {
  const { app } = require('electron')
  app.whenReady().then(run).then(() => app.quit(), () => {
    console.error('T05 Electron integration failed; check server and connection configuration')
    app.exit(1)
  })
} else {
  run().catch(error => {
    console.error('T05 integration failed:', error.code ?? error.name)
    process.exitCode = 1
  })
}
