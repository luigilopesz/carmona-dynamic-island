import type { EngineInterface, Register } from 'claude-code'

// Tells the Dynamic Island what this session is doing: one small file per session,
// %USERPROFILE%\.dynamic-island\claude\<session id>.json. It only watches, but for one thing: the island may answer a
// question Claude asks, while Claude's own prompt is up. That answer comes from no file.

// WebFetch and WebSearch keep their calls unhooked: a hook there would stop them moving to the background.
// Not so yet: terminal 2.1.356 does not read this pattern as leaving them out, and stops their move all the same.
const NOT_WEB = { tool: /^(?!Web(Fetch|Search)$)/ }

// The island that is asked: where only an administrator can write. Never from a file or the environment, as whoever
// chooses it can answer for the owner.
const ISLAND = 'C:\\Program Files\\Dynamic Island\\island.exe'
// The modes in which Claude's own prompt is up while the island is asked. Plan mode gets no buttons.
const PROMPTING = ['default', 'acceptEdits', 'auto', 'bypassPermissions']
// Never a call that names what decides the answer.
const OWN = /\.dynamic-island|dynamic island|\.claude|island\.exe|dynamic-island-ask/i

// A call Claude's check asked about, as long as it is not answered.
type Call = { key: string; taken: boolean; end?: () => void } // end: stops the wait for the island

// What this process knows about its session.
type Session = {
  asks: Map<string, string> // the call's id -> what its dialog asks, oldest first
  calls: Map<string, Call> // by the call's id, oldest first
  answer: string // the start of the last turn's answer
  limits?: object // Claude's, as last heard
  status: string
  waitingFor: string
  since: number // when `status` began
  finished: boolean // a turn of the main conversation ran to its end since work last began
  stopped: boolean // the turn under way was interrupted, or a permission in it refused
  resting: boolean // the main conversation has answered, and the session is busy with its background work only
  ended: string // the id /clear left behind: it is told of once more
  queue: Promise<unknown> // the writes, one after the other
}

// What the dialog on the screen asks. Never file contents, never an answer.
function asking(tool: string, input: unknown): string {
  const i = (input ?? {}) as { command?: string; file_path?: string; url?: string; questions?: { question?: string }[] }
  const text =
    tool === 'Bash' || tool === 'PowerShell' ? i.command
    : tool === 'AskUserQuestion' ? i.questions?.[0]?.question
    : tool === 'Read' || tool === 'Write' || tool === 'Edit' ? i.file_path
    : tool === 'WebFetch' ? i.url
    : tool === 'ExitPlanMode' ? 'Wants you to approve its plan'
    // A connector's name can be a bare number (the desktop app's): that says nothing to a person.
    : tool.replace(/^mcp__[0-9a-f-]{36}__/, '').replace(/^mcp__(.+?)__/, '$1: ').replace(/([a-z])([A-Z])/g, '$1 $2').replace(/_+/g, ' ')
  // 400 at most, and never half of an emoji.
  return String(text ?? '').slice(0, 400).replace(/[\uD800-\uDBFF]$/, '')
}

// The answer's first paragraph as plain words, for the card: without Markdown's signs, 300 characters at most.
function start(answer: string) {
  const plain = answer.slice(0, 4000).replace(/\r/g, '')
    .replace(/^[ \t]*(```.*|[-*_=]{3,}[ \t]*)$/gm, '') // code fences and rules
    .replace(/!?\[([^\]]*)\]\([^)]*\)/g, '$1') // links and pictures: their words
    .replace(/^[ \t]*(#{1,6}|>|[-*+]|\d+[.)])[ \t]+/gm, '') // headings, quotes, lists
    .replace(/\*\*|~~|`/g, '') // bold, struck through, code
    .replace(/(?<![\w*])([*_])(?=[^\s*_])([^\n]*?[^\s*_])\1(?![\w*])/g, '$2') // italics, not snake_case or 2 * 3
  return plain.trim().split(/\n\s*\n/)[0]
    .replace(/[\s\p{Cc}\u061C\u200E\u200F\u202A-\u202E\u2066-\u2069]+/gu, ' ').trim()
    .slice(0, 300).replace(/[\uD800-\uDBFF]$/, '')
}

// Claude's two windows as the last reply reported them, and when that was heard: the island takes the newest of all
// sessions'. Nothing when neither is there.
function limits(windows: readonly { kind: string; percentUsed: number; resetsAt?: string }[]) {
  const [five, week] = ['five_hour', 'seven_day'].map(kind => windows.find(w => w.kind === kind))
  if (!five && !week) return
  const end = (w?: { resetsAt?: string }) => (w?.resetsAt ? Date.parse(w.resetsAt) : undefined)
  return { at: Date.now(), hours: five?.percentUsed, hoursEnd: end(five), week: week?.percentUsed, weekEnd: end(week) }
}

const key = (tool: string, input: unknown) => tool + ' ' + JSON.stringify(input)

// What the island shows and asks Allow or Deny for: the command, or what is read, fetched or searched, whole. Nothing:
// no buttons.
function question(tool: string, input: unknown) {
  const i = (input ?? {}) as { command?: string; file_path?: string; url?: string; query?: string; dangerouslyDisableSandbox?: boolean }
  const [verb, what] =
    tool === 'Bash' || tool === 'PowerShell' ? ['', i.command]
    : tool === 'Read' ? ['Read ', i.file_path]
    : tool === 'WebFetch' ? ['Fetch ', i.url]
    : tool === 'WebSearch' ? ['Search ', i.query]
    : ['', '']
  if (!what || i.dangerouslyDisableSandbox || OWN.test(JSON.stringify(input))) return
  return (verb + what).replace(/\r\n/g, '\n').replace(/\t/g, ' ')
}

// Asks the running island, through island.exe, and waits for the owner's click for as long as the call is open. The
// island has no word, or anything goes wrong: nothing.
async function island($: EngineInterface, call: Call, request: object) {
  const child = $.process.spawn({ argv: [ISLAND, '--ask'], input: JSON.stringify(request) })
  call.end = () => void child.return?.(undefined as never) // ends the program, and with it the island's card
  let out = ''
  for await (const { stream, text } of child) {
    if (stream === 'stdout') out += text
    if (out.includes('\n')) break
  }
  return out.includes('\n') ? (JSON.parse(out) as { behavior?: string }).behavior : undefined
}

// Where this session's files belong. Nowhere for `claude -p`, an SDK program or a session started by a session.
async function place($: EngineInterface, id: string) {
  const entry = await $.env.get('CLAUDE_CODE_ENTRYPOINT')
  const home = await $.env.get('USERPROFILE')
  if ((entry !== 'cli' && entry !== 'claude-desktop') || !home) return
  if (await $.env.get('CLAUDE_CODE_CHILD_SESSION')) return
  const name = `${home}\\.dynamic-island\\claude\\${id}`
  return { entry, file: `${name}.json`, beside: `${name}.tmp` }
}

// A program that holds a file for a moment makes a rename or removal fail: tried again for half a second.
async function patiently($: EngineInterface, work: () => Promise<unknown>) {
  for (let tries = 1; ; tries++) {
    try {
      return await work()
    } catch (error) {
      if (tries === 20) throw error
      await $.clock.sleep(25)
    }
  }
}

// Written beside and renamed, so a reader sees this file whole or the one before.
async function save($: EngineInterface, s: Session, id: string, state: object) {
  const to = id !== s.ended && (await place($, id))
  if (!to) return
  const project = (await $.session.root()).split(/[\\/]+/).filter(Boolean).pop() ?? ''
  const host = (await $.env.get('CLAUDE_CODE_HOST_SESSION_ID')) || undefined
  const pid = Number(await $.env.get('CLAUDE_PID')) || undefined
  await $.fs.write(to.beside, JSON.stringify({ v: 1, session: id, host, project, entry: to.entry, pid, ...state, at: Date.now() }))
  await patiently($, () => $.fs.rename(to.beside, to.file))
}

async function remove($: EngineInterface, id: string) {
  const to = await place($, id)
  if (!to) return
  // Each by itself: one that stays held does not keep the other.
  await Promise.allSettled([to.file, to.beside].map(async path => {
    // Asked first: removing what is not there would be logged as a failure.
    if (await $.fs.exists(path)) await patiently($, () => $.fs.remove(path))
  }))
}

// In the order things happened. An error ends here: Claude never notices.
function after(s: Session, work: () => Promise<unknown>) {
  return (s.queue = s.queue.then(work).catch(() => {}))
}

// Takes the state as it is now and queues it. Nobody waits for it.
function tell($: EngineInterface, s: Session) {
  const waiting = s.status === 'waiting'
  const state = {
    status: s.status, waitingFor: s.waitingFor, finished: s.finished, resting: s.resting,
    ask: (waiting && [...s.asks.values()][0]) || '', asks: waiting ? s.asks.size : 0, since: s.since,
    answer: s.finished ? s.answer : '', limits: s.limits,
  }
  const id = $.session.id() // asked now: the busy that follows /clear still has the old one
  void after(s, async () => save($, s, await id, state))
}

// With every question answered the session is about to say what it does next, and a wait written now would be a
// wait for nothing. A turn's end can be heard before that, and the engine can fold the `busy` away altogether.
function tellUnlessAnswered($: EngineInterface, s: Session) {
  if (s.status !== 'waiting' || s.asks.size) tell($, s)
}

// The call is answered: whoever waits for the island's click on it stops.
function over(s: Session, call: string) {
  s.calls.get(call)?.end?.()
  s.calls.delete(call)
}

function answered($: EngineInterface, s: Session, call: string | undefined) {
  if (call) over(s, call)
  if (call && s.asks.delete(call)) tellUnlessAnswered($, s)
}

export const register: Register = on => {
  const s: Session = {
    asks: new Map(), calls: new Map(), answer: '', status: 'idle', waitingFor: '', since: Date.now(),
    finished: false, stopped: false, resting: false, ended: '', queue: Promise.resolve(),
  }

  on('session.state', ($, e, next) => {
    // A menu the person opened is not a wait: the session goes on doing what it did.
    if (e.waitingFor !== 'dialog open') {
      if (e.status !== s.status) {
        if (s.status === 'waiting') s.asks.clear() // answered, whatever the answer was
        if (s.status === 'idle') s.finished = false // work begins
        // a question after the answer: what follows is work, and that answer is not finished a second time
        if (s.resting && e.status === 'waiting') s.finished = false
        // the background work ended by itself: the finish stays the one it was
        if (!(s.resting && e.status === 'idle')) s.since = Date.now()
        s.resting = false
        s.status = e.status
      }
      s.waitingFor = e.waitingFor ?? ''
      tell($, s)
    }
    return next(e)
  })

  on('tool.check', async ($, e, next) => {
    const verdict = await next(e)
    if (verdict.decision === 'ask' && e.tool_use_id) {
      s.asks.set(e.tool_use_id, asking(e.tool, e.input))
      s.calls.set(e.tool_use_id, { key: key(e.tool, e.input), taken: false })
      tell($, s)
    }
    return verdict
  })
  // Claude's prompt is up, or about to be, while this waits: the first answer counts, and none is ever taken back.
  on('classic.PermissionRequest', async ($, e, next) => {
    // the event does not name the call: it is the oldest of this tool and input that nobody has taken
    const wanted = key(e.tool_name, e.tool_input)
    const [id, call] = [...s.calls].find(([, c]) => !c.taken && c.key === wanted) ?? []
    if (call) call.taken = true
    const under = await next(e)
    try {
      const text = question(e.tool_name, e.tool_input)
      if (under.decision || !id || !call || !text || !PROMPTING.includes(e.permission_mode ?? '')) return under
      const to = await place($, e.session_id)
      // the terminal draws no dialog for a sub-agent until this hook has returned
      if (!to || (e.agent_id && to.entry === 'cli')) return under
      const closed = () => next.signal.aborted || !s.calls.has(id) // answered in Claude meanwhile
      if (closed()) return under
      const behavior = await island($, call, { v: 1, session: e.session_id, text })
      if (closed()) return under
      if (behavior === 'allow') return { ...under, decision: { behavior: 'allow' as const } }
      if (behavior === 'deny') return { ...under, decision: { behavior: 'deny' as const, message: 'The owner said no on the island.' } }
    } catch {}
    return under
  })
  // With more prompts queued the session stays `waiting`, so each answered call has to be forgotten by itself:
  // at `tool.run` when it was approved, at the end of `tool.call` when it was refused.
  on('tool.run', NOT_WEB, ($, e, next) => {
    answered($, s, e.tool_use_id)
    return next(e)
  })
  on('tool.call', NOT_WEB, async ($, e, next) => {
    try {
      return await next(e)
    } finally {
      answered($, s, e.tool_use_id)
    }
  })
  // A web call is not hooked, so its answer is heard in the engine's own record of a permission settled, yes or
  // no, which comes at the answer and names the call. Managed settings and Team or Enterprise logins keep that
  // record from a mod: there an answered web question stays until the wait ends.
  // The tools are plain strings so that the engine matches them itself. With a pattern, the records of all other
  // calls came here too and held back the next state: a `busy` after a refusal was then folded away.
  on('telemetry.log', { to: 'collector', event: 'tool_decision', attributes: { tool_name: ['WebFetch', 'WebSearch'] } }, ($, e, next) => {
    answered($, s, e.attributes.tool_use_id as string | undefined)
    return next(e)
  })

  on('session.measure', ($, e, next) => {
    const heard = e.changed.includes('rateLimits') && limits(e.rateLimits)
    if (heard) {
      s.limits = heard
      tellUnlessAnswered($, s)
    }
    return next(e)
  })

  on('turn.start', ($, e, next) => {
    if (!e.agentId) {
      s.stopped = false
      s.answer = ''
      s.finished = false
      if (s.resting) s.since = Date.now()
      s.resting = false
      tellUnlessAnswered($, s)
    }
    return next(e)
  })
  // A refused permission ends the turn as an answer does; only this tells the two apart.
  on('classic.Interrupt', ($, e, next) => {
    s.stopped = true
    s.finished = s.resting = false
    tellUnlessAnswered($, s)
    return next(e)
  })
  on('turn.complete', ($, e, next) => {
    if (!e.agentId) {
      s.finished = !s.stopped && !e.isAborted && e.reason !== 'refusal'
      s.answer = s.finished && e.reason === 'answer' ? start(e.answer ?? '') : ''
      // answered while busy: from now only the background work goes on, and the island takes it for finished
      s.resting = s.finished && s.status === 'busy'
      if (s.resting) s.since = Date.now()
      tellUnlessAnswered($, s)
    }
    return next(e)
  })

  on('session.end', async ($, e, next) => {
    s.ended = e.sessionId
    s.asks.clear()
    for (const call of s.calls.keys()) over(s, call)
    s.finished = s.resting = false
    // The one write Claude Code waits for: without it the file could outlive the program.
    await after(s, () => remove($, e.sessionId))
    return next(e)
  })
}
