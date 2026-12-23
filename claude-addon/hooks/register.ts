import type { EngineInterface, Register } from 'claude-code'

// Tells the Dynamic Island what this session is doing: one small file per session,
// %USERPROFILE%\.dynamic-island\claude\<session id>.json. It only watches.

// WebFetch and WebSearch keep their calls unhooked: a hook there would stop them moving to the background.
// Not so yet: terminal 2.1.356 does not read this pattern as leaving them out, and stops their move all the same.
const NOT_WEB = { tool: /^(?!Web(Fetch|Search)$)/ }

// What this process knows about its session.
type Session = {
  asks: Map<string, string> // the call's id -> what its dialog asks, oldest first
  status: string
  waitingFor: string
  since: number // when `status` began
  finished: boolean // a turn of the main conversation ran to its end since work last began
  stopped: boolean // the turn under way was interrupted, or a permission in it refused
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
    status: s.status, waitingFor: s.waitingFor, finished: s.finished,
    ask: (waiting && [...s.asks.values()][0]) || '', asks: waiting ? s.asks.size : 0, since: s.since,
  }
  const id = $.session.id() // asked now: the busy that follows /clear still has the old one
  void after(s, async () => save($, s, await id, state))
}

// With every question answered the session is about to say what it does next, and a wait written now would be a
// wait for nothing. A turn's end can be heard before that, and the engine can fold the `busy` away altogether.
function tellUnlessAnswered($: EngineInterface, s: Session) {
  if (s.status !== 'waiting' || s.asks.size) tell($, s)
}

function answered($: EngineInterface, s: Session, call: string | undefined) {
  if (call && s.asks.delete(call)) tellUnlessAnswered($, s)
}

export const register: Register = on => {
  const s: Session = {
    asks: new Map(), status: 'idle', waitingFor: '', since: Date.now(),
    finished: false, stopped: false, ended: '', queue: Promise.resolve(),
  }

  on('session.state', ($, e, next) => {
    // A menu the person opened is not a wait: the session goes on doing what it did.
    if (e.waitingFor !== 'dialog open') {
      if (e.status !== s.status) {
        if (s.status === 'waiting') s.asks.clear() // answered, whatever the answer was
        if (s.status === 'idle') s.finished = false // work begins
        s.status = e.status
        s.since = Date.now()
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
      tell($, s)
    }
    return verdict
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

  on('turn.start', ($, e, next) => {
    if (!e.agentId) s.stopped = false
    return next(e)
  })
  // A refused permission ends the turn as an answer does; only this tells the two apart.
  on('classic.Interrupt', ($, e, next) => {
    s.stopped = true
    s.finished = false
    tellUnlessAnswered($, s)
    return next(e)
  })
  on('turn.complete', ($, e, next) => {
    if (!e.agentId) {
      s.finished = !s.stopped && !e.isAborted && e.reason !== 'refusal'
      tellUnlessAnswered($, s)
    }
    return next(e)
  })

  on('session.end', async ($, e, next) => {
    s.ended = e.sessionId
    s.asks.clear()
    s.finished = false
    // The one write Claude Code waits for: without it the file could outlive the program.
    await after(s, () => remove($, e.sessionId))
    return next(e)
  })
}
