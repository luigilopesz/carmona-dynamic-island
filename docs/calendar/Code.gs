// Hands the Dynamic Island the next meetings of your own calendar: when each starts and ends, its title and the link to
// join it. It only reads. How to set it up: README.md beside this file.

// A link to Google Meet, Zoom or Teams. The island opens no other.
var MEETING = /https:\/\/(meet\.google\.com|([a-z0-9-]+\.)*zoom\.us|teams\.microsoft\.com|teams\.live\.com)\/[^\s"'<>\\]+/i;

// The Calendar service (appsscript.json names it) is asked, not CalendarApp: only it knows the Meet link Google adds.
function doGet() {
  var now = Date.now();
  var next = (Calendar.Events.list('primary', {
    timeMin: new Date(now).toISOString(), // compared with an event's end, so what has begun comes too
    timeMax: new Date(now + 24 * 60 * 60 * 1000).toISOString(),
    singleEvents: true,
    orderBy: 'startTime',
    eventTypes: 'default',
    maxResults: 20
  }).items || [])
    .filter(function (e) {
      // an all-day event has a date and no time
      return e.start.dateTime && Date.parse(e.start.dateTime) > now - 5 * 60 * 1000 &&
        !(e.attendees || []).some(function (a) { return a.self && a.responseStatus === 'declined'; });
    })
    .slice(0, 5)
    .map(function (e) {
      var video = ((e.conferenceData || {}).entryPoints || []).filter(function (p) { return p.entryPointType === 'video'; })[0];
      var written = ((e.location || '') + ' ' + (e.description || '')).match(MEETING);
      return {
        i: e.id,
        s: Date.parse(e.start.dateTime),
        e: Date.parse(e.end.dateTime),
        t: e.summary || '',
        // a description is often a web page's text: "&" stands there as "&amp;", and a full stop may follow the link
        l: e.hangoutLink || (video && video.uri) || (written ? written[0].replace(/&amp;/g, '&').replace(/[.,;:!?)\]]+$/, '') : '')
      };
    });
  return ContentService.createTextOutput(JSON.stringify(next)).setMimeType(ContentService.MimeType.JSON);
}
