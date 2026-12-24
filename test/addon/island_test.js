// Allow and Deny from end to end: the real Claude Code against the stand-in model, the add-on, the helper it starts,
// the pipe, and a stand-in island (test\asks_test.cpp as a program, with a pipe of its own). Nothing is shown,
// nothing outside the scratch folder is written, nothing leaves this PC.
//   test\build_asks.cmd build
//   node test/addon/island_test.js [case ...]
//   OUT=<folder>    scratch (default: %TEMP%\dynamic-island-addon-test)
//   ADDON=<folder>  another copy of the add-on, to see a case fail with a rule taken out
//   CLAUDE_DESKTOP_EXE=<claude.exe>  also the cases "desktop…", with the desktop app's engine (only run, never written)
'use strict'
const assert = require('assert')
const fs = require('fs')
const net = require('net')
const os = require('os')
const path = require('path')
const { spawn, execFileSync } = require('child_process')
const rig = require('./rig')
const stub = require('./stub')

const { sleep } = rig
const root = path.resolve(process.env.OUT || path.join(os.tmpdir(), 'dynamic-island-addon-test'))
const NAME = 'asks-island.exe' // never the name of an island that runs
const exe = path.join(root, 'island', NAME)
fs.mkdirSync(path.dirname(exe), { recursive: true })
fs.copyFileSync(path.join(__dirname, '../../build/asks/asks_test.exe'), exe)

// The add-on as it is built for this test: the one thing changed is which island it starts.
const plugin = path.join(root, 'addon-island')
fs.rmSync(plugin, { recursive: true, force: true })
fs.cpSync(path.resolve(process.env.ADDON || path.join(__dirname, '../../claude-addon')), plugin, { recursive: true })
const source = path.join(plugin, 'hooks/register.ts')
const built = fs.readFileSync(source, 'utf8').replace(/const ISLAND = .*/, () => `const ISLAND = ${JSON.stringify(exe)}`)
assert.ok(built.includes(JSON.stringify(exe)), 'the island\'s path was not found in the add-on')
fs.writeFileSync(source, built)

const csv = args => execFileSync('tasklist', [...args, '/FO', 'CSV', '/NH'], { encoding: 'utf8' }).split('\n').filter(l => l.startsWith('"'))
// programs of the stand-in: the island itself, if it runs, and every helper
const programs = () => csv(['/FI', `IMAGENAME eq ${NAME}`]).length
const PIPE = `\\\\.\\pipe\\dynamic-island-test-${csv(['/FI', `PID eq ${process.pid}`])[0].split('","')[3]}`

async function until(what, why, ms = 30000) {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) {
    const got = what()
    if (got) return got
  }
  throw new Error('never: ' + (typeof why === 'function' ? why() : why))
}

// The stand-in island: what waits at it, and the owner's clicks.
async function standIn() {
  const child = spawn(exe, ['--serve'], { stdio: ['pipe', 'pipe', 'inherit'], windowsHide: true })
  let asks, buffer = ''
  const texts = []
  child.stdout.setEncoding('utf8')
  child.stdout.on('data', d => {
    const lines = (buffer += d).split('\n')
    buffer = lines.pop()
    for (const line of lines) for (const a of (asks = JSON.parse(line).asks)) if (!texts.includes(a.text)) texts.push(a.text)
  })
  await until(() => asks, 'the stand-in island')
  const gone = new Promise(ok => child.on('exit', ok))
  child.stdin.on('error', () => {})
  return {
    texts, // every text it was ever handed
    now: () => asks,
    has: (n, ms) => until(() => asks.length === n && asks, () => `${n} at the island, not ${JSON.stringify(asks)}`, ms),
    allow: ask => child.stdin.write(`allow ${ask.id}\n`),
    deny: ask => child.stdin.write(`deny ${ask.id}\n`),
    async close() {
      if (!child.stdin.writableEnded) child.stdin.end('quit\n')
      await gone
    },
  }
}

// A program of another kind that has the island's pipe.
async function stranger() {
  const heard = { calls: 0, bytes: 0 }
  const server = net.createServer(c => {
    heard.calls++
    c.on('error', () => {})
    c.on('data', d => (heard.bytes += d.length))
  })
  await new Promise(ok => server.listen(PIPE, ok))
  return { heard, close: () => new Promise(ok => server.close(ok)) }
}

// what Claude Code noticed of the add-on: nothing but a rename tried again
function quiet(debug) {
  const log = fs.existsSync(debug) ? fs.readFileSync(debug, 'utf8') : ''
  const complaints = log.split('\n').filter(l => /dynamic-island/.test(l) && /(\berror\b|\bfailed\b|\bskipped\b|\breject|\brefused\b|timed out)/i.test(l))
  assert.deepStrictEqual(complaints.filter(l => !/\$\.fs\.rename .*failed: EPERM/.test(l)), [], 'Claude Code noticed the add-on')
}

const ask = ['Bash(echo *)', 'Bash(sleep *)', 'PowerShell', 'Read', 'WebFetch', 'WebSearch']
let api
const made = (dir, file) => fs.existsSync(path.join(dir, file))
const stateOf = dir => {
  try {
    return fs.readdirSync(dir).filter(f => f.endsWith('.json')).map(f => JSON.parse(fs.readFileSync(path.join(dir, f), 'utf8')))[0]
  } catch {}
}

// ---------------------------------------------------------------- the terminal

const PROCEED = /Do you want to (proceed|allow)/
const DOWN = '\x1b[B', ESC = '\x1b', ENTER = '\r'

async function terminal(name, options, body) {
  const s = await rig.start({ root, name, api, plugin, settings: { skipWebFetchPreflight: true, permissions: { ask } }, ...options })
  try {
    await s.ready()
    // Claude's own prompt is on the screen, and old enough to take a key
    s.asked = async () => {
      await s.shows(PROCEED)
      await sleep(1200)
    }
    s.done = () => until(() => stateOf(s.stateDir)?.finished && stateOf(s.stateDir).status === 'idle', () => `${name}: done\n${s.screen()}`)
    await body(s)
    quiet(s.debug)
  } finally {
    if (!s.exited()) await s.kill()
    s.files.stop()
  }
}

const cases = {
  // Allow and Deny, while Claude's own prompt is up
  clicks: async island => terminal('clicks', {}, async s => {
    await s.prompt('probe:bash echo yes > allowed.txt')
    await s.asked()
    let [one] = await island.has(1)
    assert.strictEqual(one.text, 'echo yes > allowed.txt')
    assert.strictEqual(one.session, stateOf(s.stateDir).session)
    assert.ok(!made(s.cwd, 'allowed.txt'), 'it ran before the click')
    island.allow(one)
    await until(() => made(s.cwd, 'allowed.txt'), 'the allowed command ran')
    await s.done()

    await s.prompt('probe:bash echo no > denied.txt')
    await s.asked()
    ;[one] = await island.has(1)
    island.deny(one)
    await s.shows(/The owner said no on the island/)
    await s.done()
    assert.ok(!made(s.cwd, 'denied.txt'), 'it ran after Deny')
    assert.strictEqual(programs(), 1, 'a helper is left over')
  }),

  // each of the five tools: the event matches the call, and the island is handed what is asked
  tools: async island => terminal('tools', { env: { CLAUDE_CODE_USE_POWERSHELL_TOOL: '1' } }, async s => {
    const outside = path.join(root, 'outside.txt')
    fs.writeFileSync(outside, 'x')
    for (const [prompt, text] of [
      ['probe:powershell Get-Date', 'Get-Date'],
      [`probe:read ${outside}`, `Read ${outside}`],
      ['probe:fetch https://example.invalid/page', 'Fetch https://example.invalid/page'],
      ['probe:search island dynamics', 'Search island dynamics'],
    ]) {
      await s.prompt(prompt)
      await s.shows(/Do you want to (proceed|allow)|Yes, and don/)
      await sleep(1200)
      const [one] = await island.has(1)
      assert.strictEqual(one.text, text)
      // Claude's No: the card goes, so the event was matched to its call
      await s.key(ESC, 100)
      await island.has(0, 5000)
      await s.key('\x15', 800)
    }
    assert.strictEqual(programs(), 1, 'a helper is left over')
  }),

  // answered in Claude first: the island's card goes, at once, and nothing later counts
  claudeFirst: async island => terminal('claude-first', {}, async s => {
    await s.prompt('probe:bash sleep 9')
    await s.asked()
    await island.has(1)
    await s.key(ENTER, 100)
    await island.has(0, 3000)
    assert.strictEqual(stateOf(s.stateDir).status, 'busy', 'gone only once the command had ended')
    await s.done()

    for (const [keys, marker] of [[[DOWN, ENTER], 'no.txt'], [[ESC], 'esc.txt']]) {
      await s.prompt(`probe:bash echo x > ${marker}`)
      await s.asked()
      const [one] = await island.has(1)
      for (const k of keys) await s.key(k, 300)
      await island.has(0, 3000)
      island.allow(one) // the click that comes too late
      await sleep(1500)
      assert.ok(!made(s.cwd, marker), `it ran after No (${marker})`)
      await s.key('\x15', 300)
    }
    assert.strictEqual(programs(), 1, 'a helper is left over')

    // the terminal window closed with a question at the island
    await s.prompt('probe:bash echo open-at-close > closed.txt')
    await s.asked()
    await island.has(1)
    await s.kill()
    await island.has(0, 5000)
    await until(() => programs() === 1, 'the helper goes with its session', 5000)
  }),

  // two calls in one reply, both asked at once (Claude Code does so for commands that only read): each click is its own
  two: async island => terminal('two-asks', {}, async s => {
    await s.prompt('probe:two echo first|echo second')
    await s.asked()
    const both = await island.has(2)
    const [one, two] = ['echo first', 'echo second'].map(text => both.find(a => a.text === text))
    island.allow(two) // not the one on Claude's screen
    const [left] = await island.has(1)
    await sleep(1500)
    assert.strictEqual(left.id, one.id)
    island.deny(one)
    await s.done()
    assert.deepStrictEqual([...api.results.at(-1)].sort(), ['error: The owner said no on the island.', 'second'])
  }),

  // no island, then a stranger in its place: Claude's prompt as ever, and nothing is told
  noIsland: async island => {
    await island.close()
    await terminal('no-island', {}, async s => {
      await s.prompt('probe:bash echo x > closed.txt')
      await s.asked()
      await until(() => programs() === 0, 'the helper goes at once', 5000)
      await s.key(ENTER, 100)
      await s.done()
      assert.ok(made(s.cwd, 'closed.txt'))

      const other = await stranger()
      try {
        await s.prompt('probe:bash echo x > stranger.txt')
        await s.asked()
        await until(() => other.heard.calls === 1 && programs() === 0, 'the helper looked and left')
        assert.strictEqual(other.heard.bytes, 0, 'the stranger was told something')
        assert.ok(!made(s.cwd, 'stranger.txt'))
        await s.key(ENTER, 100)
        await s.done()
      } finally {
        await other.close()
      }
    })
  },

  // a name that reaches the answer, and a terminal sub-agent: the island is not asked
  never: async island => terminal('never', {}, async s => {
    const handed = island.texts.length
    await s.prompt('probe:bash echo .claude > name.txt')
    await s.asked()
    await sleep(1500)
    assert.deepStrictEqual([island.now(), programs()], [[], 1])
    await s.key(ENTER, 100)
    await s.done()

    await s.prompt('probe:agent echo x > agent.txt')
    await s.shows(PROCEED, 15000) // its dialog is not held back
    await sleep(1500)
    assert.deepStrictEqual([island.now(), programs()], [[], 1])
    await s.key(ENTER, 100)
    await until(() => made(s.cwd, 'agent.txt'), 'the agent ran')
    assert.strictEqual(island.texts.length, handed, island.texts.join(' | '))
  }),

  // what the add-on writes besides: the answer's start and the two limits, as a subscription's replies tell them
  writes: async () => {
    const reset = Math.floor(Date.now() / 1000) + 3600
    const own = api
    api = await stub({
      'anthropic-ratelimit-unified-status': 'allowed',
      'anthropic-ratelimit-unified-5h-utilization': '0.235', 'anthropic-ratelimit-unified-5h-reset': String(reset),
      'anthropic-ratelimit-unified-7d-utilization': '0.412', 'anthropic-ratelimit-unified-7d-reset': String(reset + 86400),
    })
    try {
      await terminal('writes', { env: { ANTHROPIC_AUTH_TOKEN: undefined, CLAUDE_CODE_OAUTH_TOKEN: 'probe-dummy-not-a-token' } }, async s => {
        await s.prompt('probe:plain')
        await s.done()
        const d = await until(() => stateOf(s.stateDir)?.limits && stateOf(s.stateDir), () => `limits\n${s.screen()}`, 10000)
        assert.match(d.answer, /^reply-\d+$/)
        const { at, ...windows } = d.limits
        assert.deepStrictEqual(windows, { hours: 23.5, hoursEnd: reset * 1000, week: 41.2, weekEnd: (reset + 86400) * 1000 })
        assert.ok(Math.abs(Date.now() - at) < 60000)
      })
    } finally {
      api.close()
      api = own
    }
  },
}

// ---------------------------------------------------------------- the desktop app's engine, driven as the app does

// A session without a terminal. `host` are the cards the app would show.
async function desktop(name, mode, body) {
  const dir = path.join(root, name)
  fs.rmSync(dir, { recursive: true, force: true })
  const sub = p => { const d = path.join(dir, p); fs.mkdirSync(d, { recursive: true }); return d }
  const home = sub('home'), config = sub('config'), cwd = sub('work/lantern-shop'), debug = path.join(dir, 'debug.log')
  fs.writeFileSync(path.join(config, 'settings.json'), JSON.stringify({ autoMemoryEnabled: false, permissions: { ask }, skipWebFetchPreflight: true }))
  const env = Object.fromEntries(Object.entries(process.env).filter(([k]) =>
    !/^(CLAUDE|ANTHROPIC|MCP_|BUN_|USE_LOCAL_OAUTH|USE_STAGING_OAUTH|AI_AGENT|HTTPS?_PROXY)/i.test(k)))
  Object.assign(env, {
    CLAUDE_CONFIG_DIR: config, USERPROFILE: home, HOME: home, APPDATA: sub('appdata'), LOCALAPPDATA: sub('localappdata'),
    TEMP: sub('temp'), TMP: sub('temp'), ANTHROPIC_BASE_URL: api.url, ANTHROPIC_AUTH_TOKEN: 'probe-dummy-not-a-key',
    CLAUDE_CODE_ENTRYPOINT: 'claude-desktop', CLAUDE_CODE_SUBAGENT_MODEL: 'haiku', DISABLE_AUTOUPDATER: '1', DISABLE_TELEMETRY: '1',
    DISABLE_ERROR_REPORTING: '1', CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC: '1', CLAUDE_CODE_DISABLE_OFFICIAL_MARKETPLACE_AUTOINSTALL: '1',
    HTTPS_PROXY: 'http://127.0.0.1:9', NO_PROXY: '127.0.0.1,localhost',
  })
  const child = spawn(process.env.CLAUDE_DESKTOP_EXE, ['-p', '--input-format', 'stream-json', '--output-format', 'stream-json', '--verbose',
    '--permission-prompt-tool', 'stdio', '--permission-mode', mode, '--model', 'haiku', '--strict-mcp-config', '--debug-file', debug, '--plugin-dir', plugin],
    { env, cwd, stdio: ['pipe', 'pipe', 'pipe'], windowsHide: true })
  const host = []
  let results = 0, buffer = '', errors = ''
  const send = o => child.stdin.write(JSON.stringify(o) + '\n')
  child.stdout.on('data', data => {
    const lines = (buffer += data).split('\n')
    buffer = lines.pop()
    for (const line of lines) {
      let m
      try { m = JSON.parse(line) } catch { continue }
      if (m.type === 'control_request' && m.request.subtype === 'can_use_tool') host.push({ id: m.request_id, ...m.request, up: true })
      else if (m.type === 'control_cancel_request') { const h = host.find(x => x.id === m.request_id); if (h) h.up = false }
      else if (m.type === 'result') results++
    }
  })
  child.stderr.on('data', d => (errors += d))
  const exited = new Promise(ok => child.on('exit', ok))
  const s = {
    cwd, stateDir: path.join(home, '.dynamic-island', 'claude'), host,
    say: text => send({ type: 'user', message: { role: 'user', content: text }, parent_tool_use_id: null, session_id: '' }),
    card: n => until(() => host.length >= n && host[n - 1], () => `${name}: card ${n} ${errors}`),
    results: n => until(() => results >= n, () => `${name}: result ${n} ${errors}`),
    // the app's own answer to a card
    answer(card, yes) {
      card.up = false
      send({ type: 'control_response', response: { subtype: 'success', request_id: card.id, response: yes ? { behavior: 'allow', updatedInput: card.input } : { behavior: 'deny', message: 'no' } } })
    },
  }
  try {
    await body(s)
    quiet(debug)
  } finally {
    child.stdin.end()
    await Promise.race([exited, sleep(20000).then(() => child.kill())])
  }
}

if (process.env.CLAUDE_DESKTOP_EXE) Object.assign(cases, {
  desktopClicks: async island => desktop('d-clicks', 'default', async s => {
    s.say('probe:bash echo yes > allowed.txt')
    let card = await s.card(1)
    let [one] = await island.has(1)
    assert.strictEqual(one.text, 'echo yes > allowed.txt')
    island.allow(one)
    await s.results(1)
    assert.ok(made(s.cwd, 'allowed.txt') && !card.up, 'allowed from the island, and the app\'s card withdrawn')

    s.say('probe:bash echo no > denied.txt')
    card = await s.card(2)
    ;[one] = await island.has(1)
    island.deny(one)
    await s.results(2)
    assert.ok(!made(s.cwd, 'denied.txt') && !card.up)

    // the app answers first: yes, then no
    s.say('probe:bash sleep 9')
    card = await s.card(3)
    await island.has(1)
    s.answer(card, true)
    await island.has(0, 3000)
    await s.results(3)
    s.say('probe:bash echo x > app-no.txt')
    card = await s.card(4)
    ;[one] = await island.has(1)
    s.answer(card, false)
    await island.has(0, 3000)
    island.allow(one)
    await s.results(4)
    assert.ok(!made(s.cwd, 'app-no.txt'), 'it ran after the app said no')

    // two at once
    s.say('probe:two echo first|echo second')
    await s.card(6)
    const both = await island.has(2)
    const [first, second] = ['echo first', 'echo second'].map(text => both.find(a => a.text === text))
    island.deny(second)
    await sleep(1500)
    assert.deepStrictEqual(island.now().map(a => a.id), [first.id], 'the first still waits')
    island.allow(first)
    await s.results(5)
    assert.deepStrictEqual([...api.results.at(-1)].sort(), ['error: The owner said no on the island.', 'first'])

    // a sub-agent: the app draws its card meanwhile, so the island is asked
    s.say('probe:agent echo x > agent.txt')
    await s.card(7)
    ;[one] = await island.has(1)
    island.allow(one)
    await until(() => made(s.cwd, 'agent.txt'), 'the agent ran')
    await until(() => programs() === 1, 'no helper is left over', 5000)

    // a name that reaches the answer
    await sleep(3000) // the agent's end starts one more turn
    const handed = island.texts.length
    s.say('probe:bash echo .claude > name.txt')
    card = await s.card(8)
    await sleep(2000)
    assert.deepStrictEqual([island.now(), programs(), island.texts.length], [[], 1, handed])
    s.answer(card, true)
    await until(() => made(s.cwd, 'name.txt'), 'the app\'s yes')
  }),

  desktopPlan: async island => desktop('d-plan', 'plan', async s => {
    const handed = island.texts.length
    s.say('probe:bash echo x > plan.txt')
    const card = await s.card(1)
    await sleep(2000)
    assert.deepStrictEqual([island.now(), programs(), island.texts.length], [[], 1, handed], 'plan mode has no buttons')
    s.answer(card, false)
    await s.results(1)
  }),

  desktopNoIsland: async island => {
    await island.close()
    await desktop('d-no-island', 'default', async s => {
      s.say('probe:bash echo x > closed.txt')
      let card = await s.card(1)
      await sleep(1500)
      assert.deepStrictEqual([programs(), card.up, made(s.cwd, 'closed.txt')], [0, true, false])
      s.answer(card, true)
      await s.results(1)
      assert.ok(made(s.cwd, 'closed.txt'))

      const other = await stranger()
      try {
        s.say('probe:bash echo x > stranger.txt')
        card = await s.card(2)
        await until(() => other.heard.calls === 1 && programs() === 0, 'the helper looked and left')
        assert.deepStrictEqual([other.heard.bytes, card.up, made(s.cwd, 'stranger.txt')], [0, true, false])
        s.answer(card, true)
        await s.results(2)
      } finally {
        await other.close()
      }
    })
  },
})

;(async () => {
  api = await stub()
  const names = process.argv.slice(2).length ? process.argv.slice(2) : Object.keys(cases)
  let failed = 0
  for (const name of names) {
    const start = Date.now()
    const island = await standIn()
    try {
      await cases[name](island)
      console.log(`ok   ${name} (${((Date.now() - start) / 1000).toFixed(1)} s)`)
    } catch (error) {
      failed++
      console.log(`FAIL ${name} (${((Date.now() - start) / 1000).toFixed(1)} s): ${error.message}`)
    }
    await island.close().catch(() => {})
  }
  console.log(failed ? `${failed} of ${names.length} failed` : `all ${names.length} ok`)
  api.close()
  process.exit(failed ? 1 : 0)
})()
