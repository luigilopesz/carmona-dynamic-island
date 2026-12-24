// The add-on in the real terminal program against the stand-in model. Every version of every state file is
// recorded and compared, in order. Nothing outside the scratch folder is written, nothing leaves this PC.
//   node test/addon/terminal_test.js [case ...]
//   OUT=<folder>    scratch (default: %TEMP%\dynamic-island-addon-test)
//   TRACE=1         print every state each session wrote
//   ADDON=<folder>  another copy of the add-on, to see a case fail with a rule taken out
//   CLAUDE_DESKTOP_EXE=<claude.exe>  also run the case "desktop" with the desktop app's engine (only run, never written)
'use strict'
const assert = require('assert')
const fs = require('fs')
const net = require('net')
const os = require('os')
const path = require('path')
const { spawn } = require('child_process')
const rig = require('./rig')
const stub = require('./stub')

const { sleep } = rig
const root = path.resolve(process.env.OUT || path.join(os.tmpdir(), 'dynamic-island-addon-test'))
// Claude Code writes its types into a plugin folder it loads, so it is given a copy: the repository stays clean.
const plugin = path.join(root, 'addon')
fs.cpSync(path.resolve(process.env.ADDON || path.join(__dirname, '../../claude-addon')), plugin, { recursive: true })
let api

// One line per state, as the island would read it.
const say = d => !d ? 'gone' : d.broken !== undefined ? 'BROKEN' : d.status === 'waiting' ? `waiting (${d.waitingFor}) ${d.asks}: ${d.ask}`
  : d.status === 'busy' ? 'busy' : d.finished ? 'done' : 'idle'
const distinct = list => list.filter((x, i) => x !== list[i - 1])
const told = (s, from, file) => distinct(s.files.versions.slice(from).filter(v => !file || v.file === file).map(v => say(v.data)))
const asked = (text, asks = 1) => `waiting (permission prompt) ${asks}: ${text}`
const question = 'waiting (input needed) 1: Which color for the probe?'
const mark = s => s.files.versions.length
const PROCEED = /Do you want to (proceed|allow)|Would you like to proceed/
const latency = []
let retried = 0

// Waits for the last expected state, then a moment more for what must not follow.
async function states(s, from, expected, file, ms = 40000) {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) {
    const got = told(s, from, file)
    if (got.length >= expected.length && got.at(-1) === expected.at(-1)) break
  }
  await sleep(1500)
  assert.deepStrictEqual(told(s, from, file), expected, `${s.name}\n${s.screen()}`)
}

// What the file says right now, given a moment to get there.
async function shown(s, expected, ms = 10000) {
  for (const end = Date.now() + ms; Date.now() < end && say(s.files.versions.at(-1)?.data) !== expected;) await sleep(50)
  assert.strictEqual(say(s.files.versions.at(-1)?.data), expected, s.screen())
}

// A proxy that takes a connection and never answers: an approved web fetch through it stays running.
async function blackHole() {
  const open = new Set()
  const server = net.createServer(c => { open.add(c); c.on('error', () => {}); c.on('close', () => open.delete(c)) })
  await new Promise(ok => server.listen(0, '127.0.0.1', ok))
  return { open, url: `http://127.0.0.1:${server.address().port}`, close: () => { for (const c of open) c.destroy(); server.close() } }
}

// The dialog is up (keys pressed in its first moments are ignored), then the key.
async function answer(s, key, dialog = PROCEED) {
  await s.shows(dialog)
  await sleep(1200)
  const from = mark(s), at = Date.now()
  await s.key(key, 100)
  return { from, at, after: () => { const v = s.files.versions[from]; if (v) latency.push(v.t - at) } }
}
const DOWN = '\x1b[B', ESC = '\x1b', ENTER = '\r'

// What must hold for every version a session ever wrote.
function sound(s, expected) {
  const last = new Map()
  for (const { file, id, data, text } of s.files.versions) {
    if (!data) { last.delete(file); continue }
    assert.strictEqual(data.broken, undefined, `half a file: ${text}`)
    const { host, pid, ...rest } = data
    assert.deepStrictEqual(Object.keys(rest), ['v', 'session', 'project', 'entry', 'status', 'waitingFor', 'finished', 'ask', 'asks', 'since', 'answer', 'at'], text)
    assert.strictEqual(`${data.session}.json`, file)
    assert.strictEqual(data.project, 'lantern-shop')
    if (data.status !== 'waiting') assert.deepStrictEqual([data.ask, data.asks, data.waitingFor], ['', 0, ''], text)
    if (!data.finished) assert.strictEqual(data.answer, '', text)
    assert.ok(!text.includes('SECRET'), `file contents or a prompt in the file: ${text}`)
    const before = last.get(file)
    if (before) {
      assert.notStrictEqual(id, before.id, `written in place: ${text}`)
      assert.ok(data.at >= before.at, 'an older state over a newer one')
      if (data.status === before.status) assert.strictEqual(data.since, before.since, `since moved: ${text}`)
      else assert.ok(data.since > before.since, `since did not move: ${text}`)
    }
    last.set(file, { ...data, id })
  }
  const log = fs.existsSync(s.debug) ? fs.readFileSync(s.debug, 'utf8') : ''
  const complaints = log.split('\n').filter(l => /dynamic-island/.test(l) && /(\berror\b|\bfailed\b|\bskipped\b|\breject|\brefused\b|timed out)/i.test(l))
  // A rename onto a file that somebody (here: this test) has open is refused and tried again. It reaches the
  // debug log alone; that the state arrived after all is what the sequence of states shows.
  const again = l => /\$\.fs\.rename \(dynamic-island\).*failed: EPERM/.test(l)
  retried += complaints.filter(again).length
  assert.deepStrictEqual(complaints.filter(l => !again(l) && !expected?.test(l)), [], 'Claude Code noticed the add-on')
}

async function session(name, { expected, ...options }, body) {
  const s = await rig.start({ root, name, api, plugin, ...options })
  try {
    await s.ready()
    await body(s)
    s.files.read()
    // TRACE=1: the states as they were written, with the milliseconds since the first one.
    if (process.env.TRACE) for (const [i, v] of s.files.versions.entries()) console.log(`   ${s.name} +${v.t - s.files.versions[0].t} ${v.file.slice(0, 4)} ${say(v.data).slice(0, 80)}`)
    sound(s, expected)
  } finally {
    if (!s.exited()) await s.kill()
    s.files.stop()
  }
  return s
}

const cases = {
  // approve, refuse (No, Esc), question answered and dismissed, what `ask` holds, /model, /clear, /exit
  dialogs: () => session('dialogs', {}, async s => {
    assert.deepStrictEqual(s.files.versions, [], 'nothing to say yet, nothing written')

    let from = mark(s)
    await s.prompt('probe:bash echo approve-me')
    let key = await answer(s, ENTER)
    await states(s, from, ['busy', asked('echo approve-me'), 'busy', 'done'])
    key.after()
    const first = s.files.versions.at(-1)
    assert.strictEqual(first.data.entry, 'cli')
    assert.deepStrictEqual(['host' in first.data, 'pid' in first.data], [false, false], 'a terminal session shows neither')

    from = mark(s)
    await s.prompt('probe:bash echo refuse-me')
    await s.shows(PROCEED)
    await sleep(1200)
    await s.key(DOWN, 300)
    key = await answer(s, ENTER)
    await states(s, from, ['busy', asked('echo refuse-me'), 'busy', 'idle'])
    key.after()

    from = mark(s)
    await s.prompt('probe:bash echo escape-me')
    await answer(s, ESC)
    await states(s, from, ['busy', asked('echo escape-me'), 'busy', 'idle'])

    from = mark(s)
    await s.prompt('probe:ask')
    key = await answer(s, ENTER, /Blue[\s\S]*cancel/)
    await states(s, from, ['busy', question, 'busy', 'done'])
    key.after()

    from = mark(s)
    await s.prompt('probe:ask')
    await answer(s, ESC, /Blue[\s\S]*cancel/)
    await states(s, from, ['busy', question, 'busy', 'idle'])

    const note = path.join(s.cwd, 'note.txt')
    from = mark(s)
    await s.prompt(`probe:write ${note}`)
    await answer(s, ESC, /Do you want to (create|proceed|make)/)
    await states(s, from, ['busy', asked(note), 'busy', 'idle'])

    from = mark(s)
    await s.prompt('probe:fetch https://example.invalid/page')
    await answer(s, ESC)
    await states(s, from, ['busy', asked('https://example.invalid/page'), 'busy', 'idle'])

    from = mark(s)
    await s.prompt('probe:bash echo ' + 'long '.repeat(120))
    await answer(s, ESC)
    await states(s, from, ['busy', asked(('echo ' + 'long '.repeat(120)).slice(0, 400)), 'busy', 'idle'])
    await s.key('\x15', 300) // a stop can put the prompt back in the input

    from = mark(s)
    await s.prompt('probe:plain')
    await states(s, from, ['busy', 'done'])

    // A menu the person opens: not a wait, and closing it does not finish anything again.
    from = mark(s)
    const done = s.files.versions.at(-1).data
    await s.prompt('/model')
    await s.shows(/esc to cancel/i)
    await sleep(2000)
    await s.key(ESC, 2000)
    assert.ok(!told(s, from).some(x => x.startsWith('waiting')), 'a menu is not a wait')
    assert.deepStrictEqual(told(s, from).filter(x => x !== 'done'), [])
    assert.strictEqual(s.files.versions.at(-1).data.since, done.since)

    // /clear: the old file goes and stays away, the new session starts afresh.
    const old = `${done.session}.json`
    from = mark(s)
    await s.prompt('/clear')
    await sleep(3000)
    await s.prompt('probe:plain')
    for (const end = Date.now() + 20000; Date.now() < end && !s.files.versions.slice(from).some(v => v.file !== old && say(v.data) === 'done');) await sleep(50)
    await sleep(1500)
    assert.deepStrictEqual(told(s, from, old), ['gone'])
    const fresh = s.files.versions.slice(from).find(v => v.file !== old).file
    assert.deepStrictEqual(told(s, from, fresh).filter(x => x !== 'idle'), ['busy', 'done'])
    assert.deepStrictEqual(fs.readdirSync(s.stateDir), [fresh])

    from = mark(s)
    await s.exit()
    assert.strictEqual(told(s, from).at(-1), 'gone')
    assert.deepStrictEqual(fs.readdirSync(s.stateDir), [], '/exit leaves nothing')
  }),

  // Esc while it writes, Esc during a tool, then the window closed with a question open
  stops: () => session('stops', {}, async s => {
    let from = mark(s)
    await s.prompt('probe:slow')
    await sleep(3000) // streaming
    await s.key(ESC, 100)
    await states(s, from, ['busy', 'idle'])
    await s.key('\x15', 300)

    from = mark(s)
    await s.prompt('probe:bash sleep 40')
    await answer(s, ENTER)
    await sleep(5000)
    await s.key(ESC, 100)
    await states(s, from, ['busy', asked('sleep 40'), 'busy', 'idle'])
    await s.key('\x15', 300)

    await s.prompt('probe:bash echo open-at-close')
    await s.shows(PROCEED)
    await sleep(1000)
    await s.kill()
    await sleep(500)
    assert.deepStrictEqual(fs.readdirSync(s.stateDir), [], 'closing the window leaves nothing')
  }),

  // a plan rejected, then approved
  plan: () => session('plan', { mode: 'plan' }, async s => {
    const plan = asked('Wants you to approve its plan')
    let from = mark(s)
    await s.prompt('probe:plan')
    await answer(s, ESC, /Would you like to proceed|Exit plan mode/)
    await states(s, from, ['busy', plan, 'busy', 'idle'])
    await s.key('\x15', 300)
    from = mark(s)
    await s.prompt('probe:plan')
    await answer(s, ENTER, /Would you like to proceed|Exit plan mode/)
    await states(s, from, ['busy', plan, 'busy', 'done'])
  }),

  // two questions waiting at once: how many, the oldest, and never an answered one
  queued: () => session('queued', {}, async s => {
    const from = mark(s)
    await s.prompt('probe:two echo first|echo second')
    await answer(s, ENTER)
    for (const end = Date.now() + 10000; Date.now() < end && !told(s, from).includes(asked('echo second'));) await sleep(50)
    await answer(s, ENTER)
    // Both are asked within a few ms: the file may or may not have said "1" first.
    for (const end = Date.now() + 20000; Date.now() < end && told(s, from).at(-1) !== 'done';) await sleep(50)
    await sleep(1500)
    assert.deepStrictEqual(told(s, from).filter(x => x !== asked('echo first')),
      ['busy', asked('echo first', 2), asked('echo second'), 'busy', 'done'], s.screen())
  }),

  // background shell; background agent with a second question while its approved command still runs
  background: () => session('background', {}, async s => {
    let from = mark(s)
    await s.prompt('probe:bg sleep 14')
    await answer(s, ENTER)
    // the shell alone does not keep it working; its end starts one more turn
    await states(s, from, ['busy', asked('sleep 14'), 'busy', 'done'])
    const quiet = s.files.versions.at(-1).data.since
    for (const end = Date.now() + 30000; Date.now() < end && s.files.versions.at(-1).data.since === quiet;) await sleep(100)
    await states(s, from, ['busy', asked('sleep 14'), 'busy', 'done', 'busy', 'done'])

    from = mark(s)
    await s.prompt('probe:agent sleep 20')
    const approved = (await answer(s, ENTER)).at
    await sleep(3000)
    await s.prompt('probe:bash echo meanwhile')
    await answer(s, ENTER)
    for (const end = Date.now() + 60000; Date.now() < end && !(told(s, from).at(-1) === 'done' && Date.now() - approved > 24000);) await sleep(200)
    await sleep(2000)
    const after = s.files.versions.slice(from)
    assert.deepStrictEqual(distinct(after.map(v => say(v.data)).filter(x => x.startsWith('waiting'))), [asked('sleep 20'), asked('echo meanwhile')])
    // Done must not hold for the second the island waits while the agent still works.
    const held = after.filter((v, i) => say(v.data) === 'done' && (i + 1 === after.length || after[i + 1].t - v.t > 900))
    assert.ok(held.length && held.every(v => v.t - approved > 19000), `done while the agent ran: ${told(s, from).join(' | ')}`)
    assert.strictEqual(told(s, from).at(-1), 'done')
  }),

  // two agents ask: the oldest is told, and once answered never again, though its command runs on
  agents: () => session('agents', {}, async s => {
    for (const [key, keys] of [[ENTER, 'approved'], ['no', 'refused']]) {
      const from = mark(s)
      const [one, two] = [`sleep 2${keys === 'approved' ? 5 : 6}`, `echo ${keys}`]
      await s.prompt(`probe:agents ${one}|${two}`)
      for (const end = Date.now() + 30000; Date.now() < end && told(s, from).at(-1) !== asked(one, 2);) await sleep(50)
      assert.strictEqual(told(s, from).at(-1), asked(one, 2), s.screen())
      await s.shows(PROCEED)
      await sleep(1200)
      if (key === 'no') await s.key(DOWN, 300)
      await s.key(ENTER, 100)
      for (const end = Date.now() + 3000; Date.now() < end && say(s.files.versions.at(-1).data) !== asked(two);) await sleep(50)
      assert.strictEqual(say(s.files.versions.at(-1).data), asked(two), `the answered one is still shown (${keys}): ${told(s, from).join(' | ')}`)
      await answer(s, ENTER)
      // until both agents and the turns their ends start are over
      for (const end = Date.now() + 60000; Date.now() < end && !(told(s, from).at(-1) === 'done' && Date.now() - s.files.versions.at(-1).t > 3000);) await sleep(200)
      assert.strictEqual(told(s, from).at(-1), 'done', told(s, from).join(' | '))
    }
  }),

  // A web call may not be hooked (it could no longer move to the background) and ends long after its answer, if it
  // is ever heard to. Approved and still running, or refused, it is never shown again.
  web: async () => {
    const hole = await blackHole()
    const options = { env: { HTTPS_PROXY: hole.url }, settings: { skipWebFetchPreflight: true, permissions: { ask: ['Bash(echo *)'] } } }
    try {
      await session('web', options, async s => {
        // one reply, two calls: the first approved and running on
        for (const [verb, one, two, textOne, textTwo] of [
          ['fetch', 'https://first.invalid/a', 'https://second.invalid/b', 'https://first.invalid/a', 'https://second.invalid/b'],
          ['search', 'alpha query', 'beta query', 'Web Search', 'Web Search'],
        ]) {
          const from = mark(s)
          await s.prompt(`probe:${verb} ${one}|${two}`)
          await shown(s, asked(textOne, 2))
          await answer(s, ENTER)
          await sleep(5000)
          assert.strictEqual(say(s.files.versions.at(-1).data), asked(textTwo), `approved and shown still (${verb}): ${told(s, from).join(' | ')}`)
          if (verb === 'fetch') assert.ok(hole.open.size, 'the approved fetch should still be running')
          await answer(s, ESC)
          await shown(s, 'idle')
          await s.key('\x15', 300)
        }

        // two background agents: the fetch of one refused while the other's command waits
        const from = mark(s)
        await s.prompt('probe:agents https://refuse.invalid/a|echo second-agent')
        await shown(s, asked('https://refuse.invalid/a', 2), 30000)
        await answer(s, ESC)
        await sleep(3000)
        assert.strictEqual(say(s.files.versions.at(-1).data), asked('echo second-agent'), `refused and shown still: ${told(s, from).join(' | ')}`)
        await answer(s, ENTER)
        await shown(s, 'done', 60000)
      })
    } finally {
      hole.close()
    }
  },

  workflow: () => session('workflow', {}, async s => {
    const from = mark(s), started = Date.now()
    await s.prompt('probe:workflow')
    await s.shows(/Run this workflow|Do you want to proceed|workflow/i)
    await sleep(2000)
    if (/Yes/.test(s.screen()) && /Do you want|Run/.test(s.screen())) await s.key(ENTER, 100)
    for (const end = Date.now() + 40000; Date.now() < end && !(told(s, from).at(-1) === 'done' && Date.now() - started > 9000);) await sleep(200)
    await sleep(2000)
    const after = s.files.versions.slice(from)
    const held = after.filter((v, i) => say(v.data) === 'done' && (i + 1 === after.length || after[i + 1].t - v.t > 900))
    assert.ok(held.length && held.every(v => v.t - started > 8000), `done while the workflow ran: ${told(s, from).join(' | ')}`)
  }),

  // two sessions at once into one folder; also the two variables a desktop session would have
  two: async () => {
    const home = path.join(root, 'two-home')
    fs.rmSync(home, { recursive: true, force: true })
    await session('two-a', { home, env: { CLAUDE_CODE_HOST_SESSION_ID: 'local_test', CLAUDE_PID: '4242' } }, async a => {
      await session('two-b', { home }, async b => {
        await a.prompt('probe:bash echo from-a')
        await a.shows(PROCEED)
        await b.prompt('probe:ask')
        await b.shows(/Blue[\s\S]*cancel/)
        await sleep(1000)
        const now = () => Object.fromEntries(fs.readdirSync(a.stateDir).map(f => JSON.parse(fs.readFileSync(path.join(a.stateDir, f), 'utf8'))).map(d => [say(d), d]))
        const both = now()
        assert.deepStrictEqual(Object.keys(both).sort(), [asked('echo from-a'), question].sort())
        assert.deepStrictEqual([both[asked('echo from-a')].host, both[asked('echo from-a')].pid], ['local_test', 4242])
        assert.strictEqual(both[question].host, undefined)
        await answer(a, ENTER)
        await sleep(3000)
        assert.deepStrictEqual(Object.keys(now()).sort(), ['done', question].sort())
        await answer(b, ESC, /Blue[\s\S]*cancel/)
        await sleep(2000)
        await b.exit()
        assert.deepStrictEqual(Object.keys(now()), ['done'], 'one ends, the other stays')
      })
    })
  },

  // claude -p, and a session started by a session: nothing at all
  silent: async () => {
    await session('child', { env: { CLAUDE_CODE_CHILD_SESSION: '1' } }, async s => {
      await s.prompt('probe:plain')
      await s.shows(/reply-\d/)
      await sleep(2000)
      assert.ok(!fs.existsSync(path.join(s.home, '.dynamic-island')), 'a child session wrote')
      await s.exit()
    })
    for (const extra of [{}, { CLAUDE_CODE_ENTRYPOINT: 'claude-desktop', CLAUDE_CODE_CHILD_SESSION: '1' }]) {
      const out = await headless('print', ['-p', 'probe:plain'], extra)
      assert.match(out.text, /reply-\d/, out.text)
      assert.ok(!fs.existsSync(path.join(out.home, '.dynamic-island')), `claude -p wrote (${JSON.stringify(extra)})`)
    }
  },

  // a folder that cannot be made: Claude works on and says nothing
  broken: async () => {
    const home = path.join(root, 'broken-home')
    fs.rmSync(home, { recursive: true, force: true })
    fs.mkdirSync(home, { recursive: true })
    fs.writeFileSync(path.join(home, '.dynamic-island'), 'a file where the folder should be')
    // the debug log may say that its writes failed, and nothing else
    await session('broken', { home, expected: /\$\.fs\.write \(dynamic-island\).*failed: ENOTDIR/ }, async s => {
      await s.prompt('probe:bash echo still-works')
      await answer(s, ENTER)
      await s.shows(/reply-\d/)
      assert.ok(!/dynamic-island|hook/i.test(s.screen()), s.screen())
      await s.exit()
    })
  },

  // the add-on must not change one character of what the model is sent
  unseen: async () => {
    const sizes = []
    for (const addon of [null, plugin]) {
      const before = api.requests.length
      await session('unseen', { plugin: addon }, async s => {
        await s.prompt('probe:plain')
        await s.shows(/reply-\d/)
        await sleep(1000)
        await s.exit()
      })
      const { system, tools, messages } = api.requests[before]
      sizes.push({ system, tools, messages })
    }
    assert.deepStrictEqual(sizes[1], sizes[0])
    console.log(`   model request with and without the add-on: ${JSON.stringify(sizes[0])}`)
  },
}

// The same add-on in the desktop app's engine, driven as an app drives it, answering its permission requests.
if (process.env.CLAUDE_DESKTOP_EXE) cases.desktop = async () => {
  const seen = []
  let timer, dir, pid
  const hole = await blackHole()
  const [one, two] = ['https://first.invalid/a', 'https://second.invalid/b']
  const out = await headless('desktop', ['-p', '--input-format', 'stream-json', '--output-format', 'stream-json', '--verbose', '--permission-prompt-tool', 'stdio', '--permission-mode', 'default'],
    { CLAUDE_CODE_ENTRYPOINT: 'claude-desktop', CLAUDE_CODE_HOST_SESSION_ID: 'local_desk', CLAUDE_CODE_PLUGIN_DIRS: plugin, HTTPS_PROXY: hole.url }, (child, home) => {
      dir = path.join(home, '.dynamic-island', 'claude')
      timer = setInterval(() => {
        try {
          for (const f of fs.readdirSync(dir).filter(f => f.endsWith('.json'))) {
            const d = JSON.parse(fs.readFileSync(path.join(dir, f), 'utf8'))
            if (say(d) !== seen.at(-1)) seen.push(say(d))
            assert.deepStrictEqual([d.entry, d.host], ['claude-desktop', 'local_desk'])
            // CLAUDE_PID is passed to nothing here, so this is what the engine itself lets the add-on see.
            const found = d.pid === undefined ? 'none' : d.pid === child.pid ? 'the engine\'s own' : 'another process\'s'
            if (found !== pid) console.log(`   pid in the desktop engine's file: ${(pid = found)}`)
          }
        } catch (e) { if (e.code === undefined) seen.push(e.message) }
      }, 5)
      const send = o => child.stdin.write(JSON.stringify(o) + '\n')
      const user = text => send({ type: 'user', message: { role: 'user', content: text }, parent_tool_use_id: null, session_id: '' })
      const queue = [['probe:bash echo refused', false], ['probe:ask', true], [`probe:fetch ${one}|${two}`, true]]
      let buffer = '', allow = true
      child.stdout.on('data', data => {
        buffer += data
        const lines = buffer.split('\n')
        buffer = lines.pop()
        for (const line of lines) {
          let m
          try { m = JSON.parse(line) } catch { continue }
          if (m.type === 'control_request' && m.request.subtype === 'can_use_tool') {
            const { input, tool_name } = m.request
            // Two fetches in one reply are asked at once: the first is approved and runs on, the second refused later.
            const yes = input.url ? input.url === one : allow
            const updatedInput = tool_name === 'AskUserQuestion' ? { ...input, answers: { [input.questions[0].question]: 'Red' } } : input
            setTimeout(() => send({ type: 'control_response', response: { subtype: 'success', request_id: m.request_id,
              response: yes ? { behavior: 'allow', updatedInput } : { behavior: 'deny', message: 'no', interrupt: true } } }), input.url === two ? 6000 : 1500)
          } else if (m.type === 'result') {
            const next = queue.shift()
            setTimeout(() => { if (next) { allow = next[1]; user(next[0]) } else child.stdin.end() }, 2000)
          }
        }
      })
      user('probe:bash echo desk')
    })
  clearInterval(timer)
  hole.close()
  // Both fetches are asked within a few ms: the file may or may not have said "1" first.
  assert.deepStrictEqual(seen.filter(x => x !== asked(one)), ['busy', asked('echo desk'), 'busy', 'done', 'busy', asked('echo refused'), 'busy', 'idle', 'busy', question, 'busy', 'done',
    'busy', asked(one, 2), asked(two), 'busy', 'idle'], out.text.slice(-2000))
  assert.deepStrictEqual(fs.readdirSync(dir), [], 'its end leaves nothing')
}

// A session without a terminal. Resolves when the program has ended.
function headless(name, args, extra = {}, drive) {
  const dir = path.join(root, name)
  fs.rmSync(dir, { recursive: true, force: true })
  const sub = p => { const d = path.join(dir, p); fs.mkdirSync(d, { recursive: true }); return d }
  const home = sub('home'), config = sub('config')
  fs.writeFileSync(path.join(config, 'settings.json'), JSON.stringify({ permissions: { ask: ['Bash(echo *)'] }, skipWebFetchPreflight: true }))
  const env = Object.fromEntries(Object.entries(process.env).filter(([k]) => !/^(CLAUDE|ANTHROPIC|MCP_|BUN_|AI_AGENT|HTTPS?_PROXY)/i.test(k)))
  Object.assign(env, {
    CLAUDE_CONFIG_DIR: config, USERPROFILE: home, HOME: home, APPDATA: sub('appdata'), LOCALAPPDATA: sub('localappdata'),
    TEMP: sub('temp'), TMP: sub('temp'), ANTHROPIC_BASE_URL: api.url, ANTHROPIC_AUTH_TOKEN: 'probe-dummy-not-a-key',
    DISABLE_AUTOUPDATER: '1', DISABLE_TELEMETRY: '1', CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC: '1',
    CLAUDE_CODE_DISABLE_OFFICIAL_MARKETPLACE_AUTOINSTALL: '1', HTTPS_PROXY: 'http://127.0.0.1:9', NO_PROXY: '127.0.0.1,localhost',
  }, extra)
  const exe = drive ? process.env.CLAUDE_DESKTOP_EXE : rig.CLAUDE
  const child = spawn(exe, [...args, '--model', 'haiku', '--strict-mcp-config', ...(drive ? [] : ['--plugin-dir', plugin])], { env, cwd: sub('work'), stdio: [drive ? 'pipe' : 'ignore', 'pipe', 'pipe'] })
  let text = ''
  child.stdout.on('data', d => (text += d))
  child.stderr.on('data', d => (text += d))
  drive?.(child, home)
  const cap = setTimeout(() => child.kill(), 60000)
  return new Promise(ok => child.on('exit', () => { clearTimeout(cap); ok({ text, home }) }))
}

;(async () => {
  api = await stub()
  const names = process.argv.slice(2).length ? process.argv.slice(2) : Object.keys(cases)
  let failed = 0
  for (const name of names) {
    const start = Date.now()
    try {
      await cases[name]()
      console.log(`ok   ${name} (${((Date.now() - start) / 1000).toFixed(1)} s)`)
    } catch (error) {
      failed++
      console.log(`FAIL ${name} (${((Date.now() - start) / 1000).toFixed(1)} s): ${error.message}`)
    }
  }
  if (latency.length) console.log(`   key press to changed file: ${latency.join(', ')} ms`)
  if (retried) console.log(`   renames refused while this test was reading, and tried again: ${retried}`)
  console.log(failed ? `${failed} of ${names.length} failed` : `all ${names.length} ok`)
  api.close()
  process.exit(failed ? 1 : 0)
})()
