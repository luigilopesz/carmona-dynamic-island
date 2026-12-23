// Runs the real terminal Claude Code under a pseudo console against the stand-in model, with everything
// it can write (config, home, AppData, temp) inside one scratch folder, and records the state files.
'use strict'
const { spawn, execFileSync } = require('child_process')
const fs = require('fs')
const path = require('path')

const CLAUDE = process.env.CLAUDE_EXE || path.join(process.env.APPDATA, 'npm/node_modules/@anthropic-ai/claude-code/bin/claude.exe')
const sleep = ms => new Promise(ok => setTimeout(ok, ms))

// pty.exe is compiled into the scratch folder with the C# compiler Windows ships.
function host(root) {
  const exe = path.join(root, 'pty.exe')
  if (!fs.existsSync(exe)) {
    fs.mkdirSync(root, { recursive: true })
    const csc = path.join(process.env.SystemRoot, 'Microsoft.NET/Framework64/v4.0.30319/csc.exe')
    execFileSync(csc, ['/nologo', `/out:${exe}`, path.join(__dirname, 'pty.cs')], { stdio: 'inherit' })
  }
  return exe
}

// Enough of a VT screen to see which dialog is up.
function screenOf(W, H) {
  let grid, x = 0, y = 0, rest = ''
  const blank = () => Array(W).fill(' ')
  const clear = () => { grid = Array.from({ length: H }, blank) }
  clear()
  const lf = () => { if (++y >= H) { grid.shift(); grid.push(blank()); y = H - 1 } }
  function csi(p, c) {
    if (/^[?>=<!]/.test(p)) { if (p === '?1049' && (c === 'h' || c === 'l')) clear(); return }
    const [a, b] = p.split(';').map(n => parseInt(n || '0', 10))
    const n = a || 1
    if (c === 'H' || c === 'f') { y = Math.min(H, n) - 1; x = Math.min(W, b || 1) - 1 }
    else if (c === 'A') y = Math.max(0, y - n)
    else if (c === 'B') y = Math.min(H - 1, y + n)
    else if (c === 'C') x = Math.min(W - 1, x + n)
    else if (c === 'D') x = Math.max(0, x - n)
    else if (c === 'G') x = Math.min(W, n) - 1
    else if (c === 'd') y = Math.min(H, n) - 1
    else if (c === 'X') grid[y].fill(' ', x, x + n)
    else if (c === 'K') grid[y].fill(' ', a === 0 ? x : 0, a === 1 ? x + 1 : W)
    else if (c === 'J') {
      if (a >= 2) clear()
      else if (a === 0) { grid[y].fill(' ', x); for (let i = y + 1; i < H; i++) grid[i] = blank() }
    }
  }
  return {
    feed(s) {
      const b = rest + s
      let i = 0
      while (i < b.length) {
        const c = b[i]
        if (c === '\x1b') {
          if (b[i + 1] === undefined) break
          if (b[i + 1] === '[') {
            const m = /^\x1b\[([0-9;?>=<!]*)[ -\/]*([@-~])/.exec(b.slice(i, i + 80))
            if (!m) { if (b.length - i < 80) break; i += 2; continue }
            csi(m[1], m[2]); i += m[0].length; continue
          }
          if (b[i + 1] === ']') {
            const m = /^\x1b\][\s\S]*?(\x07|\x1b\\)/.exec(b.slice(i))
            if (!m) break
            i += m[0].length; continue
          }
          i += 2; continue
        }
        if (c === '\r') x = 0
        else if (c === '\n') lf()
        else if (c === '\b') x = Math.max(0, x - 1)
        else if (c >= ' ') { if (x >= W) { x = 0; lf() } grid[y][x++] = c }
        i++
      }
      rest = b.slice(i)
    },
    text: () => grid.map(r => r.join('').trimEnd()).join('\n').replace(/\n+$/, ''),
  }
}

// Every version of every state file, in order. `data` is null when the file went away. `id` is the file's own
// number on the disk: a file replaced by a rename has a new one, a file written into keeps it.
function record(stateDir) {
  const versions = [], last = new Map()
  let watcher
  const read = () => {
    let names = []
    try { names = fs.readdirSync(stateDir) } catch {}
    for (const name of new Set([...names.filter(n => n.endsWith('.json')), ...last.keys()])) {
      let text = null, id = null, fd
      try {
        fd = fs.openSync(path.join(stateDir, name), 'r')
        id = fs.fstatSync(fd, { bigint: true }).ino
        text = fs.readFileSync(fd, 'utf8')
      } catch (e) { if (e.code !== 'ENOENT') continue } finally { if (fd !== undefined) fs.closeSync(fd) }
      if (last.get(name) === text || (text === null && !last.has(name))) continue
      if (text === null) last.delete(name); else last.set(name, text)
      let data = null
      if (text !== null) try { data = JSON.parse(text) } catch { data = { broken: text } }
      versions.push({ t: Date.now(), file: name, id, text, data })
    }
    if (!watcher && fs.existsSync(stateDir)) {
      watcher = fs.watch(stateDir, read)
      watcher.on('error', () => {})
    }
  }
  const timer = setInterval(read, 5)
  return { versions, read, stop() { clearInterval(timer); watcher?.close() } }
}

// One session. `home` can be shared so two sessions write into one folder.
async function start({ root, name, api, plugin, mode = 'manual', env = {}, settings = {}, args = [], home }) {
  const dir = path.join(root, name)
  fs.rmSync(dir, { recursive: true, force: true })
  home ??= path.join(dir, 'home')
  const sub = p => { const d = path.join(dir, p); fs.mkdirSync(d, { recursive: true }); return d }
  const config = sub('config'), cwd = sub('work/lantern-shop')
  fs.mkdirSync(home, { recursive: true })
  const forward = cwd.replace(/\\/g, '/')
  const trusted = { hasTrustDialogAccepted: true, hasClaudeMdExternalIncludesWarningShown: true }
  fs.writeFileSync(path.join(config, '.claude.json'), JSON.stringify({
    hasCompletedOnboarding: true, lastOnboardingVersion: '2.1.356', theme: 'dark', numStartups: 3,
    projects: { [forward]: trusted, [forward[0].toLowerCase() + forward.slice(1)]: trusted },
  }))
  fs.writeFileSync(path.join(config, 'settings.json'), JSON.stringify({
    skipWorkflowUsageWarning: true, autoMemoryEnabled: false,
    permissions: { ask: ['Bash(echo *)', 'Bash(sleep *)'] },
    ...settings,
  }))
  const clean = Object.fromEntries(Object.entries(process.env).filter(([k]) =>
    !/^(CLAUDE|ANTHROPIC|MCP_|BUN_|USE_LOCAL_OAUTH|USE_STAGING_OAUTH|AI_AGENT|API_TIMEOUT_MS|GIT_EDITOR|NoDefaultCurrentDirectoryInExePath|USERPROFILE$|HOME$|APPDATA$|LOCALAPPDATA$|TEMP$|TMP$|HTTPS?_PROXY$|NO_PROXY$)/i.test(k)))
  Object.assign(clean, {
    CLAUDE_CONFIG_DIR: config, USERPROFILE: home, HOME: home, APPDATA: sub('appdata'), LOCALAPPDATA: sub('localappdata'),
    TEMP: sub('temp'), TMP: sub('temp'),
    ANTHROPIC_BASE_URL: api.url, ANTHROPIC_AUTH_TOKEN: 'probe-dummy-not-a-key', CLAUDE_CODE_SUBAGENT_MODEL: 'haiku',
    DISABLE_AUTOUPDATER: '1', DISABLE_TELEMETRY: '1', DISABLE_ERROR_REPORTING: '1',
    CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC: '1', CLAUDE_CODE_DISABLE_OFFICIAL_MARKETPLACE_AUTOINSTALL: '1',
    // Nothing leaves this PC: whatever still tries finds a closed port.
    HTTPS_PROXY: 'http://127.0.0.1:9', NO_PROXY: '127.0.0.1,localhost', TERM: 'xterm-256color',
  }, env)

  const debug = path.join(dir, 'debug.log')
  const argv = [CLAUDE, '--model', 'haiku', '--permission-mode', mode, '--strict-mcp-config', '--debug-file', debug,
    ...(plugin ? ['--plugin-dir', plugin] : []), ...args]
  const quote = a => /[\s"]/.test(a) || a === '' ? '"' + a.replace(/(\\*)"/g, '$1$1\\"').replace(/(\\+)$/, '$1$1') + '"' : a
  const screen = screenOf(120, 40)
  const stateDir = path.join(home, '.dynamic-island', 'claude')
  const files = record(stateDir)
  let exited = false, output = ''
  const child = spawn(host(root), ['120', '40', cwd, argv.map(quote).join(' ')], { env: clean })
  child.stdout.setEncoding('utf8')
  child.stdout.on('data', s => { screen.feed(s); output += s })
  child.stderr.resume()
  child.on('exit', () => (exited = true))

  const s = {
    name, dir, cwd, home, stateDir, files, debug,
    screen: () => screen.text(),
    output: () => output,
    exited: () => exited,
    async shows(re, ms = 30000) {
      for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (re.test(screen.text())) return
      throw new Error(`${name}: the screen never showed ${re}\n${screen.text()}`)
    },
    async key(k, pause = 400) { child.stdin.write(k); await sleep(pause) },
    // Text and Enter go separately so the terminal does not take them for a paste.
    async prompt(text) { child.stdin.write(text); await sleep(500); child.stdin.write('\r'); await sleep(100) },
    async exit() {
      await s.prompt('/exit')
      for (const end = Date.now() + 15000; !exited && Date.now() < end;) await sleep(100)
      if (!exited) await s.kill()
      files.read()
    },
    // Closing the console is closing the terminal window; the host ends what is left after 10 s.
    async kill() {
      child.stdin.end()
      for (const end = Date.now() + 15000; !exited && Date.now() < end;) await sleep(100)
      files.read()
    },
    async ready() {
      await s.shows(/for shortcuts|mode on|Claude Code v/, 40000)
      await sleep(2500)
    },
  }
  return s
}

module.exports = { start, sleep, CLAUDE }
