// docs/calendar/Code.gs against made-up Google objects: what it asks the Calendar service and what it hands out. Nothing
// leaves this PC. Exit code 1 on any failure.   node test\calendar_test.js
const assert = require('assert')
const fs = require('fs')
const path = require('path')
const vm = require('vm')

const read = file => fs.readFileSync(path.join(__dirname, '../docs/calendar', file), 'utf8')
const now = Date.UTC(2026, 0, 15, 12, 0)
const at = minutes => new Date(now + minutes * 60000).toISOString()
const event = (id, from, more) => ({ id, summary: 'T ' + id, start: { dateTime: at(from) }, end: { dateTime: at(from + 30) }, ...more })

// what the script makes of a calendar that holds `items`
function ask(items) {
  const asked = []
  const google = {
    Calendar: { Events: { list: (calendar, options) => (asked.push([calendar, options]), { items }) } },
    ContentService: { MimeType: { JSON: 'json' }, createTextOutput: text => ({ setMimeType: type => ({ text, type }) }) },
  }
  vm.createContext(google)
  vm.runInContext(`Date.now = () => ${now}`, google)
  vm.runInContext(read('Code.gs'), google)
  const out = google.doGet()
  return { asked, type: out.type, list: JSON.parse(out.text) }
}

let failures = 0
function check(what, test) {
  try {
    test()
    console.log('ok   ' + what)
  } catch (error) {
    console.log(`FAIL ${what}: ${error.message.split('\n').slice(0, 8).join(' ')}`)
    failures++
  }
}

check('it asks for the main calendar\'s next 24 hours, one by one, soonest first', () => {
  const [[calendar, options], ...more] = ask([]).asked
  assert.strictEqual(more.length, 0)
  assert.strictEqual(calendar, 'primary')
  assert.deepStrictEqual({ ...options }, {
    timeMin: at(0), timeMax: at(24 * 60), singleEvents: true, orderBy: 'startTime', eventTypes: 'default', maxResults: 20,
  })
})

check('an empty calendar is an empty list', () => {
  assert.deepStrictEqual(ask(undefined).list, [])
  assert.strictEqual(ask([]).type, 'json')
})

check('each event in the form the island reads', () => {
  assert.deepStrictEqual(ask([event('a', 10)]).list, [{ i: 'a', s: now + 600000, e: now + 2400000, t: 'T a', l: '' }])
  assert.strictEqual(ask([event('b', 10, { summary: undefined })]).list[0].t, '', 'one without a title')
})

check('no all-day ones, none declined, none begun more than 5 minutes ago', () => {
  const me = responseStatus => ({ attendees: [{ responseStatus: 'declined' }, { self: true, responseStatus }] })
  const ids = ask([
    event('long ago', -6),
    event('just begun', -4),
    { id: 'all day', summary: '', start: { date: '2026-01-15' }, end: { date: '2026-01-16' } },
    event('declined', 5, me('declined')),
    event('somebody else declined', 6, me('accepted')),
    event('not answered', 7, me('needsAction')),
  ]).list.map(e => e.i)
  assert.deepStrictEqual(ids, ['just begun', 'somebody else declined', 'not answered'])
})

check('the first 5 of those', () => {
  const items = [event('gone', -20)].concat([1, 2, 3, 4, 5, 6, 7].map(n => event('n' + n, n)))
  assert.deepStrictEqual(ask(items).list.map(e => e.i), ['n1', 'n2', 'n3', 'n4', 'n5'])
})

const link = more => ask([event('x', 10, more)]).list[0].l
const points = [{ entryPointType: 'phone', uri: 'tel:+1-555-0100' }, { entryPointType: 'video', uri: 'https://zoom.us/j/222' }]
const written = { location: 'https://zoom.us/j/333', description: 'https://zoom.us/j/444' }

check('the link: Google\'s own Meet link', () => {
  const meet = 'https://meet.google.com/abc-defg-hij'
  assert.strictEqual(link({ hangoutLink: meet, conferenceData: { entryPoints: points }, ...written }), meet)
})
check('else the conference\'s video link, not its telephone', () => {
  assert.strictEqual(link({ conferenceData: { entryPoints: points }, ...written }), 'https://zoom.us/j/222')
})
check('else the first that stands in the place or the description', () => {
  assert.strictEqual(link({ conferenceData: { entryPoints: [points[0]] }, ...written }), 'https://zoom.us/j/333')
  assert.strictEqual(link({ description: '<a href="x">https://teams.microsoft.com/l/meetup?a=1&amp;b=2</a>.' }), 'https://teams.microsoft.com/l/meetup?a=1&b=2')
  assert.strictEqual(link({ description: 'join at https://us02web.zoom.us/j/5.' }), 'https://us02web.zoom.us/j/5')
  assert.strictEqual(link({ location: 'Room 3', description: 'https://example.com/x' }), '')
  assert.strictEqual(link({ conferenceData: {} }), '')
})

check('the manifest: the Calendar service, and only the right to read events', () => {
  const manifest = JSON.parse(read('appsscript.json'))
  assert.deepStrictEqual(manifest.dependencies, { enabledAdvancedServices: [{ userSymbol: 'Calendar', serviceId: 'calendar', version: 'v3' }] })
  assert.deepStrictEqual(manifest.oauthScopes, ['https://www.googleapis.com/auth/calendar.events.readonly'])
})

console.log(failures ? `${failures} FAILED` : 'all ok')
process.exitCode = failures ? 1 : 0
