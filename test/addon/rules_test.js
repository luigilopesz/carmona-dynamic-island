// The add-on's rules against a stand-in engine, for what a real terminal cannot provoke: slow and failing
// writes, the order of events. terminal_test.js proves the same add-on in the real program.
//   node --experimental-strip-types --test test/addon/rules_test.js
'use strict'
const test = require('node:test')
const assert = require('node:assert')
const path = require('path')
const { pathToFileURL } = require('url')

// ADDON points at another copy, to see a test fail with a rule taken out.
const addon = process.env.ADDON || path.join(__dirname, '../../claude-addon')
const loaded = import(pathToFileURL(path.join(addon, 'hooks/register.ts')).href)

const HOME = 'C:\\Users\\someone'
const FOLDER = `${HOME}\\.dynamic-island\\claude`
const ENV = { CLAUDE_CODE_ENTRYPOINT: 'cli', USERPROFILE: HOME }
const tick = () => new Promise(ok => setImmediate(ok))

async function engine(env = ENV) {
  const { register } = await loaded
  const hooks = {}, files = new Map(), seen = [], paths = []
  const fake = { id: 'first', root: 'C:\\work\\lantern-shop', write: async () => {}, rename: async () => {}, remove: async () => {} }
  // What the add-on started: the test says what each prints, and sees whether it was ended.
  const spawned = []
  const spawn = ({ argv, input }) => {
    const pieces = []
    let wake, over = false
    const more = () => { wake?.(); wake = undefined }
    const child = {
      argv, input: JSON.parse(input), ended: false,
      say(text) { pieces.push({ stream: 'stdout', text }); more() },
      exit() { over = true; more() },
    }
    spawned.push(child)
    return {
      [Symbol.asyncIterator]() { return this },
      async next() {
        if (fake.unstartable) throw new Error('ENOENT')
        while (!pieces.length && !over) await new Promise(ok => (wake = ok))
        return pieces.length ? { value: pieces.shift(), done: false } : { done: true }
      },
      async return() { child.ended = over = true; more(); return { done: true } },
    }
  }
  const $ = {
    process: { spawn },
    env: { get: async name => env[name] },
    session: { id: async () => fake.id, root: async () => fake.root },
    clock: { sleep: ms => new Promise(ok => setTimeout(ok, ms)) },
    fs: {
      write: async (to, text) => { paths.push(to); await fake.write(to, text); files.set(to, text) },
      rename: async (from, to) => {
        await fake.rename(from, to)
        files.set(to, files.get(from)); files.delete(from)
        seen.push(JSON.parse(files.get(to)))
      },
      exists: async p => files.has(p),
      remove: async p => { await fake.remove(p); if (!files.delete(p)) throw new Error('ENOENT') },
    },
  }
  register((event, a, b) => (hooks[event] ??= []).push(b ? { matcher: a, fn: b } : { fn: a }))

  const matches = (matcher, e) => Object.entries(matcher ?? {}).every(([k, m]) =>
    typeof m === 'string' ? m === e[k] : Array.isArray(m) ? m.includes(e[k]) : m instanceof RegExp ? m.test(e[k]) : matches(m, e[k]))
  const results = { 'tool.check': { decision: 'ask' }, 'tool.call': { result: 'done' }, 'tool.run': { result: 'done' } }
  const fire = async (event, e = {}, verdict = results[event]) => {
    for (const { matcher, fn } of hooks[event] ?? []) if (matches(matcher, e)) await fn($, e, async () => verdict)
  }
  const settle = async () => { for (let i = 0; i < 50; i++) await tick() }
  return {
    fake, files, seen, paths, fire, settle, spawned,
    // Claude is about to show its prompt: the hook runs beside it. `answer` is what the hook returns in the end.
    async permission(tool_name, tool_input, { mode = 'default', agent_id, under = {}, signal = new AbortController().signal, meanwhile } = {}) {
      const next = Object.assign(async () => { await meanwhile?.(); return under }, { signal })
      const { fn } = hooks['classic.PermissionRequest'][0]
      const answer = fn($, { session_id: fake.id, tool_name, tool_input, permission_mode: mode, agent_id }, next)
      await settle()
      return { answer, child: spawned.at(-1) }
    },
    async measure(rateLimits, changed = ['context', 'rateLimits']) { await fire('session.measure', { rateLimits, changed }); await settle() },
    async said(answer, reason = 'answer', agentId) { await fire('turn.complete', { reason, answer, isAborted: reason === 'aborted', agentId }); await settle() },
    file: (id = fake.id) => { const text = files.get(`${FOLDER}\\${id}.json`); return text && JSON.parse(text) },
    async state(status, waitingFor) { await fire('session.state', { status, waitingFor }); await settle() },
    async ask(tool, input, id = tool, decision = 'ask') { await fire('tool.check', { tool, input, tool_use_id: id }, { decision }); await settle() },
    // The engine's record of a permission settled: at the person's answer, or at once when a rule said so.
    async decide(tool, decision, id = tool) {
      await fire('telemetry.log', { to: 'collector', event: 'tool_decision', attributes: { tool_name: tool, tool_use_id: id, decision } })
      await settle()
    },
    async run(tool, id = tool) { await fire('tool.run', { tool, tool_use_id: id }); await settle() },
    async turn(reason = 'answer', agentId) { await fire('turn.complete', { reason, isAborted: reason === 'aborted', agentId }); await settle() },
  }
}

test('the file says what the session does, in the agreed shape', async () => {
  const e = await engine()
  const before = Date.now()
  await e.state('busy')
  await e.ask('Bash', { command: 'echo hi' })
  await e.state('waiting', 'permission prompt')
  const { since, at, ...rest } = e.file()
  assert.deepStrictEqual(rest, { v: 1, session: 'first', project: 'lantern-shop', entry: 'cli',
    status: 'waiting', waitingFor: 'permission prompt', finished: false, resting: false, ask: 'echo hi', asks: 1, answer: '' })
  assert.ok(since >= before && at >= since)
  assert.deepStrictEqual([...e.files.keys()], [`${FOLDER}\\first.json`], 'nothing left beside it')
})

test('the desktop app: its session id and process, when they can be seen', async () => {
  const e = await engine({ ...ENV, CLAUDE_CODE_ENTRYPOINT: 'claude-desktop', CLAUDE_CODE_HOST_SESSION_ID: 'local_abc', CLAUDE_PID: '1234' })
  await e.state('busy')
  assert.strictEqual(e.file().entry, 'claude-desktop')
  assert.strictEqual(e.file().host, 'local_abc')
  assert.strictEqual(e.file().pid, 1234)
})

test('since is when the status began and stays while the status does', async () => {
  const e = await engine()
  await e.state('busy')
  await e.ask('Bash', { command: 'a' }, '1')
  await e.state('waiting', 'permission prompt')
  const { since } = e.file()
  await new Promise(ok => setTimeout(ok, 15))
  await e.ask('Bash', { command: 'b' }, '2')
  await e.state('waiting', 'input needed')
  assert.strictEqual(e.file().since, since)
  assert.strictEqual(e.file().waitingFor, 'input needed')
})

test('only a person\'s own session writes anything', async () => {
  for (const env of [
    { ...ENV, CLAUDE_CODE_ENTRYPOINT: 'sdk-cli' },
    { ...ENV, CLAUDE_CODE_ENTRYPOINT: undefined },
    { ...ENV, CLAUDE_CODE_CHILD_SESSION: '1' },
    { ...ENV, CLAUDE_CODE_ENTRYPOINT: 'claude-desktop', CLAUDE_CODE_CHILD_SESSION: '1' },
    { ...ENV, USERPROFILE: undefined },
  ]) {
    const e = await engine(env)
    await e.state('busy')
    await e.turn()
    await e.state('idle')
    await e.fire('session.end', { sessionId: 'first', reason: 'other' })
    assert.deepStrictEqual(e.paths, [], JSON.stringify(env))
  }
})

test('one write after the other: a slow one is never overtaken', async () => {
  const e = await engine()
  let slow = 30
  e.fake.write = () => new Promise(ok => setTimeout(ok, slow, (slow = 0)))
  await e.state('busy')
  await e.ask('Bash', { command: 'echo hi' })
  await e.state('waiting', 'permission prompt')
  await e.state('idle')
  await new Promise(ok => setTimeout(ok, 100))
  const states = e.seen.map(s => s.status).filter((s, i, all) => s !== all[i - 1])
  assert.deepStrictEqual(states, ['busy', 'waiting', 'idle'])
  assert.strictEqual(e.file().status, 'idle')
})

test('a write is whole or not there: written beside and renamed', async () => {
  const e = await engine()
  await e.state('busy')
  assert.deepStrictEqual(e.paths, [`${FOLDER}\\first.tmp`])
  assert.ok(e.file())
})

test('Claude Code waits for no write, also when one never ends or fails', async t => {
  for (const broken of [() => new Promise(() => {}), async () => { throw new Error('disk full') }]) {
    const e = await engine()
    e.fake.write = broken
    const all = (async () => {
      await e.fire('session.state', { status: 'busy' })
      await e.fire('tool.check', { tool: 'Bash', input: { command: 'x' }, tool_use_id: '1' })
      await e.fire('tool.run', { tool: 'Bash', tool_use_id: '1' })
      await e.fire('tool.call', { tool: 'Bash', tool_use_id: '1' })
      await e.fire('turn.start', {})
      await e.fire('turn.complete', { reason: 'answer', isAborted: false })
      await e.fire('classic.Interrupt', { reason: 'stop' })
      await e.fire('telemetry.log', { to: 'collector', event: 'tool_decision', attributes: { tool_name: 'WebFetch', tool_use_id: '1' } })
      return 'returned'
    })()
    const late = new Promise(ok => setTimeout(ok, 200, 'still waiting'))
    assert.strictEqual(await Promise.race([all, late]), 'returned')
    await e.settle()
  }
})

test('after a failed write the next one still happens', async () => {
  const e = await engine()
  e.fake.write = async () => { throw new Error('disk full') }
  await e.state('busy')
  e.fake.write = async () => {}
  await e.state('idle')
  assert.strictEqual(e.file().status, 'idle')
})

test('a reader holding the file open only delays the rename', async () => {
  const e = await engine()
  let refusals = 3
  e.fake.rename = async () => { if (refusals-- > 0) throw new Error('EPERM') }
  await e.state('busy')
  await new Promise(ok => setTimeout(ok, 300))
  assert.strictEqual(e.file()?.status, 'busy')
})

test('a program holding the file only delays its removal', async () => {
  const e = await engine()
  await e.state('busy')
  let refusals = 3
  e.fake.remove = async () => { if (refusals-- > 0) throw new Error('EBUSY') }
  await e.fire('session.end', { sessionId: 'first', reason: 'clear' })
  assert.deepStrictEqual([...e.files.keys()], [], 'gone by the time session.end returns')
})

test('a file that stays held does not keep the one written beside it', async () => {
  const e = await engine()
  await e.state('busy')
  e.files.set(`${FOLDER}\\first.tmp`, '{}') // as a rename that never got through leaves it
  e.fake.remove = async p => { if (p.endsWith('.json')) throw new Error('EBUSY') }
  await e.fire('session.end', { sessionId: 'first', reason: 'other' })
  assert.deepStrictEqual([...e.files.keys()], [`${FOLDER}\\first.json`])
})

test('ask is what the dialog asks, never a file\'s contents, at most 400 characters', async () => {
  const cases = [
    ['Bash', { command: 'npm test', description: 'SECRET' }, 'npm test'],
    ['PowerShell', { command: 'Get-Date' }, 'Get-Date'],
    ['AskUserQuestion', { questions: [{ question: 'Red or blue?', options: [{ label: 'SECRET' }] }] }, 'Red or blue?'],
    ['Read', { file_path: 'C:\\a.txt' }, 'C:\\a.txt'],
    ['Write', { file_path: 'C:\\b.txt', content: 'SECRET' }, 'C:\\b.txt'],
    ['Edit', { file_path: 'C:\\c.txt', old_string: 'SECRET', new_string: 'SECRET' }, 'C:\\c.txt'],
    ['WebFetch', { url: 'https://example.com/a', prompt: 'SECRET' }, 'https://example.com/a'],
    ['ExitPlanMode', { plan: 'SECRET' }, 'Wants you to approve its plan'],
    ['NotebookEdit', { new_source: 'SECRET' }, 'Notebook Edit'],
    ['mcp__gmail__send_message', { body: 'SECRET' }, 'gmail: send message'],
    // the desktop app's connectors are numbers, not names
    ['mcp__f68fdc06-4902-453c-86aa-704b599881b7__create_event', {}, 'create event'],
    ['Bash', {}, ''],
    ['Bash', { command: 'x'.repeat(900) }, 'x'.repeat(400)],
    ['Bash', { command: 'x'.repeat(399) + '\u{1F600}' }, 'x'.repeat(399)],
  ]
  for (const [tool, input, expected] of cases) {
    const e = await engine()
    await e.state('busy')
    await e.ask(tool, input)
    await e.state('waiting', 'permission prompt')
    assert.strictEqual(e.file().ask, expected, tool)
  }
})

test('several at once: how many, and the oldest; an answered one is never shown again', async () => {
  for (const [tool, answered] of [
    ['Bash', e => e.run('Bash', '1')], // approved, and may run for hours
    ['Bash', async e => { await e.fire('tool.call', { tool: 'Bash', tool_use_id: '1' }); await e.settle() }], // refused
    // A web call ends long after its answer, or (refused) is never heard to end: the answer's record is all there is.
    ['WebFetch', e => e.decide('WebFetch', 'accept', '1')], // one reply, two fetches: the first approved and running on
    ['WebFetch', e => e.decide('WebFetch', 'reject', '1')], // one background agent's fetch refused, another's prompt waits
    ['WebSearch', e => e.decide('WebSearch', 'accept', '1')],
    ['WebSearch', e => e.decide('WebSearch', 'reject', '1')],
  ]) {
    const e = await engine()
    await e.state('busy')
    await e.ask(tool, { command: 'first', url: 'first' }, '1')
    await e.state('waiting', 'permission prompt')
    await e.ask('Bash', { command: 'second' }, '2')
    assert.deepStrictEqual([e.file().ask, e.file().asks], [tool === 'WebSearch' ? 'Web Search' : 'first', 2])
    await answered(e)
    assert.deepStrictEqual([e.file().ask, e.file().asks, e.file().status], ['second', 1, 'waiting'])
  }
})

test('nothing hooks the calls of a web fetch or search, so they can still move to the background', async () => {
  for (const [tool, event] of [['WebFetch', 'tool.call'], ['WebFetch', 'tool.run'], ['WebSearch', 'tool.call'], ['WebSearch', 'tool.run']]) {
    const e = await engine()
    await e.state('busy')
    await e.ask(tool, { url: 'first' }, '1')
    await e.state('waiting', 'permission prompt')
    await e.ask('Bash', { command: 'second' }, '2')
    await e.fire(event, { tool, tool_use_id: '1' })
    await e.settle()
    assert.strictEqual(e.file().asks, 2, `${tool} ${event} was heard`)
  }
})

// The engine folds a burst of states to the latest, so the busy after an answer may never be told.
test('a turn that ends before the session says it is busy writes no wait for nothing', async () => {
  const e = await engine()
  await e.state('busy')
  await e.ask('WebFetch', { url: 'a' })
  await e.state('waiting', 'permission prompt')
  await e.decide('WebFetch', 'reject')
  await e.fire('classic.Interrupt', { reason: 'permission_denied' })
  await e.settle()
  await e.turn()
  await e.state('idle')
  assert.deepStrictEqual(e.seen.filter(s => s.status === 'waiting').map(s => s.asks), [1])
  assert.deepStrictEqual([e.file().status, e.file().finished], ['idle', false])
})

test('leaving waiting forgets every question', async () => {
  const e = await engine()
  await e.state('busy')
  await e.ask('Bash', { command: 'old' }, '1')
  assert.deepStrictEqual([e.file().ask, e.file().asks], ['', 0], 'nothing is on the screen yet')
  await e.state('waiting', 'permission prompt')
  await e.state('busy')
  assert.deepStrictEqual([e.file().ask, e.file().asks, e.file().waitingFor], ['', 0, ''])
  await e.ask('Bash', { command: 'new' }, '2')
  await e.state('waiting', 'permission prompt')
  assert.deepStrictEqual([e.file().ask, e.file().asks], ['new', 1])
})

test('a call that is allowed is never a question, also while it runs and another is asked about', async () => {
  const e = await engine()
  await e.state('busy')
  await e.ask('Bash', { command: 'asked' }, '1')
  await e.state('waiting', 'permission prompt')
  await e.ask('WebFetch', { url: 'allowed' }, '2', 'allow') // another agent's, allowed by a rule, and running on
  assert.deepStrictEqual([e.file().ask, e.file().asks], ['asked', 1])
})

test('a call that is not asked about is not a question', async () => {
  const e = await engine()
  await e.state('busy')
  await e.fire('tool.check', { tool: 'Bash', input: { command: 'query' } }) // a mod's own question: no call
  await e.state('waiting', 'permission prompt')
  assert.strictEqual(e.file().asks, 0)
})

const work = async (e, ...between) => {
  await e.state('busy')
  await e.fire('turn.start', {})
  for (const step of between) await step()
}

test('finished: only after a turn of the main conversation that was not stopped or refused', async () => {
  const stop = reason => e => async () => { await e.fire('classic.Interrupt', { reason }); await e.settle() }
  for (const [name, steps, finished] of [
    ['answered', e => [() => e.turn()], true],
    ['API error', e => [() => e.turn('error')], true],
    ['Esc', e => [stop('stop')(e), () => e.turn('aborted')], false],
    ['aborted', e => [() => e.turn('aborted')], false],
    ['model refusal', e => [() => e.turn('refusal')], false],
    ['permission refused', e => [stop('permission_denied')(e), () => e.turn()], false],
    ['question dismissed, told late', e => [() => e.turn(), stop('permission_denied')(e)], false],
    ['only an agent ended', e => [() => e.turn('answer', 'agent-1')], false],
  ]) {
    const e = await engine()
    await work(e, ...steps(e))
    await e.state('idle')
    assert.strictEqual(e.file().finished, finished, name)
  }
})

test('the turn after a refused one can finish, also without an idle between', async () => {
  const e = await engine()
  await work(e, async () => { await e.fire('classic.Interrupt', { reason: 'permission_denied' }) }, () => e.turn())
  await e.fire('turn.start', {})
  await e.turn()
  await e.state('idle')
  assert.strictEqual(e.file().finished, true)
})

test('new work is not finished, and a command that only flashes busy shows no second finish', async () => {
  const e = await engine()
  await work(e, () => e.turn())
  await e.state('idle')
  await e.state('busy')
  assert.strictEqual(e.file().finished, false)
  await e.state('idle')
  assert.strictEqual(e.file().finished, false)
})

test('a menu the person opened is not a wait', async () => {
  const e = await engine()
  await work(e, () => e.turn())
  await e.state('idle')
  const before = e.file()
  await e.state('waiting', 'dialog open')
  assert.deepStrictEqual(e.file(), before)
  await e.state('idle')
  assert.deepStrictEqual([e.file().status, e.file().finished, e.file().since], ['idle', true, before.since])
  await e.state('busy')
  await e.state('waiting', 'dialog open')
  assert.strictEqual(e.file().status, 'busy')
})

test('/clear: the old file goes and stays away, the new session starts afresh', async () => {
  const e = await engine()
  await work(e, () => e.turn())
  await e.ask('Bash', { command: 'left over' })
  await e.state('idle')
  await e.fire('session.end', { sessionId: 'first', reason: 'clear' })
  assert.strictEqual(e.file('first'), undefined, 'gone by the time session.end returns')
  // The engine still tells one busy under the old id, and changes it right after.
  const stray = e.fire('session.state', { status: 'busy' })
  e.fake.id = 'second'
  await stray
  await e.settle()
  assert.strictEqual(e.file('first'), undefined)
  assert.strictEqual(e.file('second'), undefined, 'the stray busy is the old session\'s')
  await e.state('idle')
  assert.strictEqual(e.file('first'), undefined)
  assert.deepStrictEqual([e.file('second').status, e.file('second').finished], ['idle', false])
  await e.state('busy')
  await e.state('waiting', 'permission prompt')
  assert.strictEqual(e.file('second').asks, 0)
})

test('the session\'s end removes its file, after any write under way', async () => {
  const e = await engine()
  let release
  e.fake.write = () => new Promise(ok => (release = ok))
  await e.state('busy')
  const ended = e.fire('session.end', { sessionId: 'first', reason: 'prompt_input_exit' })
  await e.settle()
  e.fake.write = async () => {}
  release()
  await ended
  assert.deepStrictEqual([...e.files.keys()], [])
})

test('answering the only question writes no empty "needs you" before the session says it is busy', async () => {
  const e = await engine()
  await e.state('busy')
  await e.ask('Bash', { command: 'only' }, '1')
  await e.state('waiting', 'permission prompt')
  await e.run('Bash', '1')
  assert.deepStrictEqual([e.file().status, e.file().ask, e.file().asks], ['waiting', 'only', 1])
  await e.state('busy')
  assert.deepStrictEqual([e.file().status, e.file().ask, e.file().asks], ['busy', '', 0])
})

// ---------- the answer's start and the limits ----------

test('a finished turn leaves the start of its answer: one paragraph, no Markdown signs, 300 at most', async () => {
  const cases = [
    ['Done. I fixed the total.\n\nThen a second paragraph.', 'Done. I fixed the total.'],
    ['## Summary\n**Fixed** the `cart.ts` total and *both* tests.\n- one\n- two', 'Summary Fixed the cart.ts total and both tests. one two'],
    ['> See [the notes](https://example.com/x?a=1) in my_file_name.py, __init__ and 2 * 3 * 4.', 'See the notes in my_file_name.py, __init__ and 2 * 3 * 4.'],
    ['\n\n```js\nconst a = 1\n```\n\nAfter the code.', 'const a = 1'],
    ['---\n\n1. first\n2. ~~second~~ _third_', 'first second third'],
    ['a\u0007b\u202e\tc', 'a b c'],
    ['x'.repeat(900), 'x'.repeat(300)],
    ['x'.repeat(299) + '\u{1F600}', 'x'.repeat(299)],
    ['', ''],
  ]
  for (const [answer, expected] of cases) {
    const e = await engine()
    await work(e, () => e.said(answer))
    await e.state('idle')
    assert.strictEqual(e.file().answer, expected, JSON.stringify(answer.slice(0, 60)))
  }
})

test('the answer is the main conversation\'s, only of a turn that answered, and gone at the next one', async () => {
  const e = await engine()
  await work(e, () => e.said('first'))
  await e.said('an agent\'s', 'answer', 'agent-1')
  await e.state('idle')
  assert.strictEqual(e.file().answer, 'first')
  await e.state('busy')
  await e.fire('turn.start', {})
  await e.state('idle')
  assert.strictEqual(e.file().answer, '')
  for (const reason of ['aborted', 'refusal', 'error']) {
    await work(e, () => e.said('partial', reason))
    await e.state('idle')
    assert.strictEqual(e.file().answer, '', reason)
  }
  // a refused permission ends the turn as an answer does
  await work(e, () => e.fire('classic.Interrupt', { reason: 'permission_denied' }), () => e.said('refused'))
  await e.state('idle')
  assert.strictEqual(e.file().answer, '')
})

test('answered while the background work goes on: resting until the next turn; an idle after it is the same finish', async () => {
  const e = await engine()
  const later = () => new Promise(ok => setTimeout(ok, 15))
  const now = () => { const f = e.file(); return [f.status, f.finished, f.resting, f.answer] }
  await work(e)
  const began = e.file().since
  await later()
  await e.said('Done.')
  assert.deepStrictEqual(now(), ['busy', true, true, 'Done.'])
  const answered = e.file().since
  assert.ok(answered > began, 'since it answered')
  await later()
  await e.fire('turn.start', {})
  await e.settle()
  assert.deepStrictEqual(now(), ['busy', false, false, ''])
  assert.ok(e.file().since > answered, 'work begins anew')
  await e.said('All of it.')
  const { since } = e.file()
  await later()
  await e.state('idle')
  assert.deepStrictEqual([...now(), e.file().since], ['idle', true, false, 'All of it.', since])
})

test('a question, an interrupt or a refusal ends the rest, and the answer is not finished a second time', async () => {
  const e = await engine()
  await work(e, () => e.said('Done.'))
  await e.ask('Bash', { command: 'an agent\'s' })
  await e.state('waiting', 'permission prompt')
  assert.deepStrictEqual([e.file().status, e.file().resting], ['waiting', false])
  await e.state('busy')
  assert.deepStrictEqual([e.file().finished, e.file().resting], [false, false])
  await e.state('idle')
  assert.strictEqual(e.file().finished, false)
  for (const stop of [() => e.fire('classic.Interrupt', { reason: 'stop' }), () => e.said('no', 'refusal')]) {
    await work(e, () => e.said('Done.'))
    assert.strictEqual(e.file().resting, true)
    await stop()
    await e.settle()
    assert.deepStrictEqual([e.file().finished, e.file().resting], [false, false])
    await e.state('idle')
  }
})

test('the limits go into the file with the time they were heard', async () => {
  const e = await engine()
  await e.state('busy')
  assert.ok(!('limits' in e.file()), 'none heard, none written')
  const before = Date.now()
  await e.measure([
    { kind: 'five_hour', percentUsed: 23.5, resetsAt: '2026-12-23T20:40:00.000Z' },
    { kind: 'seven_day', percentUsed: 41, resetsAt: '2026-12-27T08:00:00.000Z' },
    { kind: 'spend_limit', percentUsed: 7 },
  ])
  const { at, ...windows } = e.file().limits
  assert.deepStrictEqual(windows, { hours: 23.5, hoursEnd: Date.parse('2026-12-23T20:40:00Z'), week: 41, weekEnd: Date.parse('2026-12-27T08:00:00Z') })
  assert.ok(at >= before && at <= Date.now())
  await new Promise(ok => setTimeout(ok, 15))
  await e.measure([{ kind: 'five_hour', percentUsed: 99 }], ['context']) // the windows did not move
  await e.state('idle')
  assert.deepStrictEqual(e.file().limits, { at, ...windows }, 'an old reading keeps its time')
  await e.measure([], ['rateLimits'])
  assert.deepStrictEqual(e.file().limits, { at, ...windows })
})

// ---------- Allow and Deny ----------

const ISLAND = 'C:\\Program Files\\Dynamic Island\\island.exe'
const ALLOW = '{"behavior":"allow"}\n', DENY = '{"behavior":"deny"}\n'
// a session in which Claude is about to ask about one call
async function asking(tool = 'Bash', input = { command: 'echo hi' }, { env, id = '1', ...more } = {}) {
  const e = await engine(env)
  await e.state('busy')
  await e.ask(tool, input, id)
  return { e, ...(await e.permission(tool, input, more)) }
}
// what the hook returns, or 'waiting'
const now = answer => Promise.race([answer, new Promise(ok => setTimeout(ok, 30, 'waiting'))])

test('a question is handed to the island by its fixed path, with the whole text of what is asked', async () => {
  for (const [tool, input, text] of [
    ['Bash', { command: 'npm test\r\n\tnpm run build ' + 'x'.repeat(900), description: 'not sent' }, 'npm test\n npm run build ' + 'x'.repeat(900)],
    ['PowerShell', { command: 'Get-Date' }, 'Get-Date'],
    ['Read', { file_path: 'C:\\a\\b.txt' }, 'Read C:\\a\\b.txt'],
    ['WebFetch', { url: 'https://example.com/a', prompt: 'not sent' }, 'Fetch https://example.com/a'],
    ['WebSearch', { query: 'island dynamics' }, 'Search island dynamics'],
  ]) {
    const { e, child, answer } = await asking(tool, input)
    assert.deepStrictEqual(child.argv, [ISLAND, '--ask'])
    assert.deepStrictEqual(child.input, { v: 1, session: 'first', text })
    assert.strictEqual(await now(answer), 'waiting', 'the hook waits for the click, beside Claude\'s own prompt')
    assert.strictEqual(e.spawned.length, 1)
    child.exit()
  }
})

test('the click is the decision; anything else leaves Claude\'s own prompt to it', async () => {
  const none = { matcher: 'x' } // what the hooks beneath returned, untouched
  for (const [says, expected] of [
    [ALLOW, { ...none, decision: { behavior: 'allow' } }],
    [DENY, { ...none, decision: { behavior: 'deny', message: 'The owner said no on the island.' } }],
    ['{"behavior":"always"}\n', none],
    ['{"behavior":"allow"}', none], // not a whole line
    ['rubbish\n', none],
    ['', none],
  ]) {
    const { child, answer } = await asking('Bash', { command: 'echo hi' }, { under: none })
    if (says) child.say(says)
    child.exit()
    assert.deepStrictEqual(await answer, expected, JSON.stringify(says))
  }
  // the island is not installed
  const e = await engine()
  e.fake.unstartable = true
  await e.ask('Bash', { command: 'echo hi' }, '1')
  assert.deepStrictEqual(await (await e.permission('Bash', { command: 'echo hi' }, { under: none })).answer, none)
})

test('no buttons: other tools, names that reach the answer, other modes, and where Claude draws no prompt meanwhile', async () => {
  const never = async (why, ...args) => {
    const { e, answer } = await asking(...args)
    assert.deepStrictEqual([await now(answer), e.spawned.length], [{}, 0], why)
  }
  for (const tool of ['Write', 'Edit', 'NotebookEdit', 'AskUserQuestion', 'ExitPlanMode', 'mcp__gmail__send', 'Agent'])
    await never(tool, tool, { command: 'x', file_path: 'x', url: 'x', query: 'x' })
  for (const [tool, input] of [
    ['Bash', { command: 'cat ~/.dynamic-island/claude/a.json' }],
    ['Bash', { command: 'ls "C:/Program Files/DYNAMIC ISLAND"' }],
    ['Bash', { command: 'rm ~/.claude/settings.json' }],
    ['Bash', { command: 'taskkill /im Island.EXE' }],
    ['PowerShell', { command: 'gci \\\\.\\pipe\\dynamic-island-ask-1' }],
    ['Read', { file_path: 'C:\\Users\\someone\\.claude\\x' }],
    ['Bash', { command: 'echo hi', description: 'writes .claude' }],
  ]) await never(JSON.stringify(input), tool, input)
  await never('outside the sandbox', 'Bash', { command: 'echo hi', dangerouslyDisableSandbox: true })
  await never('nothing to show', 'Bash', { command: '' })
  await never('nothing to show', 'Read', {})
  for (const mode of ['plan', 'dontAsk', undefined, 'something-new'])
    await never('mode ' + mode, 'Bash', { command: 'echo hi' }, { mode: mode ?? null })
  for (const env of [{ ...ENV, CLAUDE_CODE_ENTRYPOINT: 'sdk-cli' }, { ...ENV, CLAUDE_CODE_CHILD_SESSION: '1' }])
    await never('not a person\'s session', 'Bash', { command: 'echo hi' }, { env })
  // the terminal draws no dialog for a sub-agent until the hook has returned; the desktop app does
  await never('a sub-agent in the terminal', 'Bash', { command: 'echo hi' }, { agent_id: 'a1' })
  const desktop = await asking('Bash', { command: 'echo hi' }, { env: { ...ENV, CLAUDE_CODE_ENTRYPOINT: 'claude-desktop' }, agent_id: 'a1' })
  assert.strictEqual(desktop.e.spawned.length, 1, 'a sub-agent in the desktop app')
  desktop.child.exit()
  for (const mode of ['acceptEdits', 'auto', 'bypassPermissions']) {
    const { child, e } = await asking('Bash', { command: 'echo hi' }, { mode })
    assert.strictEqual(e.spawned.length, 1, mode)
    child.exit()
  }
  // another hook has already said; a call Claude's check never asked about
  const decided = { decision: { behavior: 'allow' } }
  const other = await asking('Bash', { command: 'echo hi' }, { under: decided })
  assert.deepStrictEqual([await now(other.answer), other.e.spawned.length], [decided, 0])
  const e = await engine()
  await e.ask('Bash', { command: 'echo hi' }, '1', 'allow')
  assert.deepStrictEqual([await now((await e.permission('Bash', { command: 'echo hi' })).answer), e.spawned.length], [{}, 0])
})

test('answered in Claude first: the helper is ended and its late answer counts for nothing', async () => {
  for (const [name, tool, answered] of [
    ['yes', 'Bash', e => e.run('Bash', '1')],
    ['no', 'Bash', async e => { await e.fire('tool.call', { tool: 'Bash', tool_use_id: '1' }); await e.settle() }],
    ['a web call', 'WebFetch', e => e.decide('WebFetch', 'accept', '1')],
    ['the session ends', 'Bash', async e => { await e.fire('session.end', { sessionId: 'first', reason: 'other' }) }],
  ]) {
    const { e, child, answer } = await asking(tool, { command: 'x', url: 'x' })
    await answered(e)
    child.say(ALLOW)
    assert.deepStrictEqual([child.ended, await now(answer)], [true, {}], name)
  }
  // answered while the hooks beneath were still at work: the island is not asked at all
  const e = await engine()
  await e.state('busy')
  await e.ask('Bash', { command: 'echo hi' }, '1')
  const { answer } = await e.permission('Bash', { command: 'echo hi' }, { meanwhile: () => e.run('Bash', '1') })
  assert.deepStrictEqual([await now(answer), e.spawned.length], [{}, 0])
  // Claude's own No in the terminal stops the hook
  const stop = new AbortController()
  const last = await asking('Bash', { command: 'echo hi' }, { signal: stop.signal })
  stop.abort()
  last.child.say(ALLOW)
  assert.deepStrictEqual(await last.answer, {})
})

test('two at once: each click is its own call\'s, the second may be first', async () => {
  const e = await engine()
  await e.state('busy')
  await e.ask('Bash', { command: 'echo same' }, '1')
  await e.ask('Bash', { command: 'echo same' }, '2')
  const one = await e.permission('Bash', { command: 'echo same' })
  const two = await e.permission('Bash', { command: 'echo same' })
  two.child.say(DENY)
  assert.strictEqual((await two.answer).decision.behavior, 'deny')
  assert.strictEqual(await now(one.answer), 'waiting')
  await e.run('Bash', '2')
  assert.strictEqual(one.child.ended, false, 'the other one\'s end is not this one\'s')
  one.child.say(ALLOW)
  assert.strictEqual((await one.answer).decision.behavior, 'allow')
})
