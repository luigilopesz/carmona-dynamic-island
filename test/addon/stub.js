// The stand-in model: a local Messages API whose replies the prompt chooses.
// "probe:<verb> <arg>" in the last user text picks the reply; after a tool result comes a short "reply-N".
'use strict'
const http = require('http')

const question = { questions: [{ question: 'Which color for the probe?', header: 'Color', multiSelect: false,
  options: [{ label: 'Red', description: 'warm' }, { label: 'Blue', description: 'cool' }] }] }
const bash = command => ({ name: 'Bash', input: { command, description: 'probe command' } })
const fetch = url => ({ name: 'WebFetch', input: { url, prompt: 'SECRET-PROMPT' } })
const search = query => ({ name: 'WebSearch', input: { query } })
const agent = prompt => ({ name: 'Agent', input: { description: 'probe agent', prompt, subagent_type: 'general-purpose', run_in_background: true } })

function decide(body, next) {
  const last = [...body.messages].reverse().find(m => m.role === 'user')
  const blocks = typeof last.content === 'string' ? [{ type: 'text', text: last.content }] : last.content
  // Only text after the last tool_result counts: a refused call and the next prompt share one message.
  const after = blocks.slice(blocks.map(b => b.type).lastIndexOf('tool_result') + 1)
  const text = after.filter(b => b.type === 'text').map(b => b.text).join('\n')
  const found = [...text.matchAll(/probe:(\w+)[ \t]*([^\n<]*)/g)].pop()
  // A web search is a request of its own with the model's search tool: left unanswered, the search stays running.
  if (body.tools?.some(t => t.type?.startsWith('web_search'))) return { text: 'nothing', wait: 60000 }
  // Side requests (titles and the like) carry no tools.
  if (!(body.tools ?? []).length) return { text: '{"title":"Stub session","isNewTopic":true}' }
  if (!found) return { text: next() }
  const [, verb, arg] = found
  if (verb === 'bash') return { calls: [bash(arg)] }
  if (verb === 'two') return { calls: arg.split('|').map(bash) }
  if (verb === 'powershell') return { calls: [{ name: 'PowerShell', input: { command: arg, description: 'probe command' } }] }
  if (verb === 'read') return { calls: [{ name: 'Read', input: { file_path: arg } }] }
  if (verb === 'bg') return { calls: [{ name: 'Bash', input: { command: arg, description: 'probe background', run_in_background: true } }] }
  if (verb === 'ask') return { calls: [{ name: 'AskUserQuestion', input: question }] }
  if (verb === 'write') return { calls: [{ name: 'Write', input: { file_path: arg, content: 'SECRET-FILE-CONTENT' } }] }
  if (verb === 'fetch') return { calls: arg.split('|').map(fetch) }
  if (verb === 'search') return { calls: arg.split('|').map(search) }
  // The plan is the reply's text and the call has no input, so no plan file is written.
  if (verb === 'plan') return { before: '# Probe plan\n\n1. Print hi.', calls: [{ name: 'ExitPlanMode', input: {} }] }
  if (verb === 'agent') return { calls: [agent(`probe:bash ${arg}`)] }
  // two agents at once, the second asking later than the first; an address makes the first fetch it
  if (verb === 'agents') return { calls: arg.split('|').map((command, i) => agent(`probe:${i ? 'later' : command.startsWith('https:') ? 'fetch' : 'bash'} ${command}`)) }
  if (verb === 'later') return { calls: [bash(arg)], wait: 4000 }
  if (verb === 'workflow') return { calls: [{ name: 'Workflow', input: { script: "export const meta = { name: 'probe', description: 'probe workflow' }\nreturn await agent('probe:silent 6000')" } }] }
  if (verb === 'slow') return { text: next(), lines: Number(arg) || 150 }
  if (verb === 'silent') return { text: next(), wait: Number(arg) || 20000 }
  return { text: next() }
}

// headers: more of them on every reply, as the ones that tell of a subscription's limits
module.exports = function stub(headers = {}) {
  let n = 0
  const requests = [], results = [] // results: what the calls of one reply gave back, in their order
  const pause = ms => new Promise(ok => setTimeout(ok, ms))
  const server = http.createServer((req, res) => {
    let raw = ''
    req.on('data', c => (raw += c))
    req.on('end', async () => {
      const count = req.url.includes('count_tokens')
      if (!req.url.startsWith('/v1/messages') || count) {
        res.writeHead(count ? 200 : 404, { 'content-type': 'application/json' })
        return res.end(count ? '{"input_tokens":10}' : '{}')
      }
      const body = JSON.parse(raw)
      const got = [body.messages.findLast(m => m.role === 'user')?.content].flat().filter(b => b?.type === 'tool_result')
      if (got.length) results.push(got.map(b => (b.is_error ? 'error: ' : '') + [b.content].flat().map(c => c.text ?? c).join('')))
      const size = v => JSON.stringify(v ?? '').length
      if ((body.tools ?? []).length) requests.push({ system: size(body.system), tools: size(body.tools), messages: size(body.messages), names: body.tools.map(t => t.name).join(' ') })
      const r = decide(body, () => `reply-${++n}`)
      const id = () => `toolu_probe${Date.now()}_${++n}`
      const msg = { id: `msg_${Date.now()}`, type: 'message', role: 'assistant', model: body.model, content: [], stop_reason: null,
        stop_sequence: null, usage: { input_tokens: 10, output_tokens: 1 } }
      const blocks = [
        ...(r.before || r.text ? [{ type: 'text', text: r.before ?? r.text }] : []),
        ...(r.calls ?? []).map(c => ({ type: 'tool_use', id: id(), ...c })),
      ]
      const stop = r.calls ? 'tool_use' : 'end_turn'
      if (!body.stream) {
        res.writeHead(200, { 'content-type': 'application/json' })
        return res.end(JSON.stringify({ ...msg, stop_reason: stop, content: blocks }))
      }
      // "silent" sends nothing for a while, as a model still thinking.
      for (let i = 0; i < (r.wait ?? 0) / 200 && !res.destroyed; i++) await pause(200)
      res.writeHead(200, { 'content-type': 'text/event-stream', ...headers })
      const send = d => res.write(`event: ${d.type}\ndata: ${JSON.stringify(d)}\n\n`)
      send({ type: 'message_start', message: msg })
      for (const [index, block] of blocks.entries()) {
        const call = block.type === 'tool_use'
        send({ type: 'content_block_start', index, content_block: call ? { ...block, input: {} } : { type: 'text', text: '' } })
        const delta = t => send({ type: 'content_block_delta', index, delta: call ? { type: 'input_json_delta', partial_json: t } : { type: 'text_delta', text: t } })
        delta(call ? JSON.stringify(block.input) : block.text)
        // A slow reply keeps streaming so there is something to interrupt.
        for (let i = 0; i < (r.lines ?? 0) && !res.destroyed; i++) { await pause(200); delta(`\n\nline ${i}`) }
        send({ type: 'content_block_stop', index })
      }
      send({ type: 'message_delta', delta: { stop_reason: stop, stop_sequence: null }, usage: { output_tokens: 5 } })
      send({ type: 'message_stop' })
      res.end()
    })
  })
  return new Promise(ok => server.listen(0, '127.0.0.1', () => ok({
    url: `http://127.0.0.1:${server.address().port}`, requests, results,
    close: () => { server.closeAllConnections(); server.close() },
  })))
}
