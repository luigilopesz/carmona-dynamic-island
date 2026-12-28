# Spotify Web API: what the "+" sends and gets

Read on 23 December 2026 from public pages of developer.spotify.com; no request to Spotify's API or login. "Not documented": the pages read do not say.
`D` = https://developer.spotify.com/personal/documentation/web-api. Parameters and statuses of requests 1 to 3 and the removal are also in
https://developer.spotify.com/reference/web-api/open-api-schema-personal.yaml. Every token, id, song and artist below is invented.

Scopes to ask for, all three: `user-read-currently-playing user-library-read user-library-modify` (D/concepts/scopes).
The app owner needs Spotify Premium, or every request returns 403 (D/tutorials/building-with-ai).

## Login: the authorize page (D/concepts/authorization-code-pkce-flow)

Opened in the browser: `GET https://accounts.spotify.com/authorize`, all parameters in the query, percent-encoded:

    ?client_id=<id>&response_type=code&redirect_uri=http%3A%2F%2F127.0.0.1%3A8912%2Fcallback&state=<random>
    &scope=user-read-currently-playing%20user-library-read%20user-library-modify&code_challenge_method=S256&code_challenge=<challenge>

Required: `client_id`, `response_type`, `redirect_uri`, `code_challenge_method`, `code_challenge`. `state` recommended, `scope` optional (without it: public data only).

- Verifier: cryptographically random, 43 to 128 characters of letters, digits, `_` `.` `-` `~`. A new one for each request; never sent to `/authorize`.
- Challenge: SHA-256 of the verifier's bytes, base64url: `+` to `-`, `/` to `_`, no `=`.
- `state`: a random string; compare before using `code`; a mismatch is rejected. Its length: not documented.

Redirect address (D/concepts/redirect_uri):
- HTTP is allowed only on a loopback IP with a port: `http://127.0.0.1:8912/callback` or `http://[::1]:8912/callback`. `localhost` is not allowed.
- It must match a registered one character for character (a trailing slash counts). Exception: in a PKCE request any port is accepted on a loopback
  address if the path matches. So register port 8912; another free port works. The token request repeats the exact string sent to `/authorize`.

The browser comes back (D/concepts/authorization):
- Approved: `GET /callback?code=<code>&state=<state>`
- Refused: `GET /callback?error=<error>&state=<state>`: `access_denied` (user declined), `invalid_scope`, `server_error` (try again).
- Wrong client id, or a redirect address that is not registered: Spotify shows its error in the browser and sends nothing back.
- A code works once. Its lifetime and length: not documented.

## Code for tokens (D/concepts/authorization-code-pkce-flow)

`POST https://accounts.spotify.com/api/token`, header `Content-Type: application/x-www-form-urlencoded`. No `Authorization` header, no secret.
Form, all required: `grant_type=authorization_code`, `code`, `redirect_uri`, `client_id`, `code_verifier`. Success: `200`:

    {"access_token":"AT-invented-1","token_type":"Bearer","scope":"user-read-currently-playing user-library-read user-library-modify",
     "expires_in":3600,"refresh_token":"RT-invented-1"}

Failure (D/concepts/authorization): `{"error":"invalid_grant","error_description":"Authorization code expired"}`. Errors named: `invalid_grant` (code
expired or already used), `invalid_client` (wrong client id), `unsupported_grant_type`. Their HTTP status here: not documented. Decide by `error`.

## Refresh (D/concepts/refresh-tokens)

Same address and header. Form: `grant_type=refresh_token`, `refresh_token`, `client_id`. No secret. Optional `scope` can only narrow.
Success has the same fields as above, but `refresh_token` is not always there. If it is: store it and use it next time, the old one stops working.
If it is not: keep the old one. When a new one is issued: not documented.

    {"access_token":"AT-invented-2","token_type":"Bearer","expires_in":3600,"scope":"user-read-currently-playing user-library-read user-library-modify"}

- `invalid_grant` (expired, revoked or already replaced): delete the stored token, log in again, never retry it. For an expired one the status is `400`
  (https://developer.spotify.com/blog/2026-06-18-refresh-token-expiration).
- `invalid_client`: the app's client id is wrong. Keep the token; logging in again does not help.
- Network error, time-out, `429`, `5xx`: keep the token and try later.

Lifetimes: access token 1 hour (`expires_in`, seconds). Refresh token 6 months (180 days) from the login; refreshing does not extend it. It also
stops when the user removes the app's access from their Spotify account.

## All four API requests (D/concepts/api-calls, D/concepts/access-token)

Header `Authorization: Bearer <access_token>`. Every parameter is in the query. No request body, also not for PUT and DELETE.

- `401`, token missing, invalid or expired: `{"error":{"status":401,"message":"Missing/invalid/expired access token"}}`. Refresh, repeat once; a second
  401: stop and have the user log in again.
- `403`: a scope is missing, the user is not the owner or on the allowlist, or the owner has no Premium. Logging in again does not help (reference
  pages). The body may not be JSON: the allowlist one is the plain line `Check settings on https://developer.spotify.com/dashboard, the user may not
  be registered.` (D/concepts/user-management). A login that succeeds does not prove that requests will.
- `429` (D/concepts/rate-limits-personal): header `Retry-After`, in seconds. Rate limit: `{"error":{"status":429,"message":"Too many requests"}}`.
  Quota used up: the same with `"reason":"QUOTA_EXCEEDED"`; do not retry before `Retry-After`, which can be much longer. The limits are not published;
  the quota is shared by all apps of one developer account.
- `400`: something is wrong with the request. The library pages show `{"status":400,"message":"..."}`, without the `error` wrapper.
- `500`, `502`, `503`: retry with a growing delay, if running it twice is harmless.
- `message` texts can change: branch on the status (and `reason`), never on the text.

## 1. What is playing (D/reference/get-the-users-currently-playing-track)

`GET https://api.spotify.com/v1/me/player/currently-playing`. Scope `user-read-currently-playing`. Optional query `market`, `additional_types`
(`track`, `episode`): send neither. Success `200` with JSON; `204` "Playback not available or active", no body. Errors named: 401, 403, 429.

Fields to read: `currently_playing_type` (`track`, `episode`, `ad`, `unknown`), `item` (object or `null`), and in it `type`, `id`, `name`,
`artists[].name`, `is_local`. Also there: `is_playing`, `progress_ms`, `timestamp`, `context`, `actions`, `item.uri`, `item.album`.
A usable track: status 200, `currently_playing_type` = `track`, `item.type` = `track`, `is_local` not true, a good `id`.
The documentation calls an id "base-62" (D/concepts/spotify-uris-ids) and gives no length; the brief's check is 22 letters and digits, as its examples have.

    {"is_playing":true,"progress_ms":41230,"timestamp":1798020000000,"currently_playing_type":"track",
     "item":{"type":"track","id":"3zInventedTrackId00001","uri":"spotify:track:3zInventedTrackId00001","name":"Paper Lanterns","is_local":false,
             "artists":[{"type":"artist","name":"The Quiet Harbours"},{"type":"artist","name":"Mira Vell"}]}}

    {"is_playing":true,"currently_playing_type":"ad","item":null}

- Nothing playing: `204` as above.
- Paused: not documented (whether 200 with the item or 204). `is_playing` is only described as true if something is playing: do not depend on it.
- Podcast: `currently_playing_type` is `episode`. What `item` holds without `additional_types=episode`: not documented. Count it as no track.
- Local file: `is_local` is true. Its `id` in this answer: not documented. In playlists it has `id` null and a `spotify:local:` URI, which the
  URI-taking endpoints refuse with 400 (D/concepts/playlists). Count it as no track.
- How soon this answer follows a song change, and what a private session returns: not documented.
- Market: with a user token the account's country wins over `market` (reference page). Elsewhere a market can make Spotify return another copy of a
  track, with another id, the original in `linked_from`, and changes must use the original
  (https://developer.spotify.com/business/documentation/web-api/concepts/track-relinking). That page does not list this request, and personal apps no
  longer get `linked_from` (D/references/changes/february-2026). Whether `id` or `name` here can differ from the saved copy: not documented.

## 2. Is it saved (D/reference/check-library-contains)

`GET https://api.spotify.com/v1/me/library/contains?uris=spotify%3Atrack%3A3zInventedTrackId00001`
`uris` required: Spotify URIs (not bare ids), comma-separated, at most 40; send one. Success `200`, an array of booleans:

    [false]

Scope for a track: `user-library-read` (D/concepts/scopes). The reference page lists it together with `user-follow-read` and `playlist-read-private`
without saying that a track needs only the first. Errors named: 400, 401, 403, 429.

## 3. Save (D/reference/save-library-items) and remove (D/reference/remove-library-items)

`PUT https://api.spotify.com/v1/me/library?uris=spotify%3Atrack%3A3zInventedTrackId00001` saves.
`DELETE` on the same address removes. Both: `uris` in the query as above, no body, scope `user-library-modify`, success `200` with no body.
Errors named: 400, 401, 403, 429. Saving a saved track, or removing one that is not saved: not documented.
The pages say "the current user's library"; that this is the list the app calls Liked Songs: not said on them.
The older `/me/tracks` save, remove and check requests are not for personal apps any more (D/references/changes/february-2026).

## The owner registers the app

The Dashboard sits behind a login that was not used, so labels, order and extra fields may differ. The form's screenshot on D/concepts/apps was
not opened. A Spotify Premium account is needed.

1. Open https://developer.spotify.com/dashboard and log in (D/concepts/user-management).
2. Click **Create app** (D/concepts/apps).
3. **App name**: `Liked Button` (any name; it must not begin with "Spot" or sound like Spotify, https://developer.spotify.com/policy, VI).
   Users see it at login.
4. **App description**: `Saves the song I am playing to my library.` (D/concepts/apps)
5. **Redirect URI**: `http://127.0.0.1:8912/callback` (D/concepts/redirect_uri). Check that it is listed before saving.
6. Tick the box for the **Developer Terms of Service and Design Guidelines** (D/tutorials/getting-started). The policy that comes with them forbids
   this beside lyrics from another service (https://developer.spotify.com/policy, III.5).
7. Click **Save**. No other field or choice is documented for this form. If it asks which API, this uses the **Web API**.
8. The app overview shows **Client ID** (also under **Settings**): copy it. The client secret is not needed; do not copy it (D/concepts/apps).
   The same page should show **Web API tier**: Personal (D/concepts/access-tiers).
9. **User Management**: add nobody. The owner is always allowed (D/concepts/user-management).
10. Copy the Client ID, right-click the island, **API keys**, **Spotify**, **Paste**. (It is kept in `%USERPROFILE%\.dynamic-island\spotify-client-id.txt`.)

Every 6 months the login runs out: click the "+" and approve again.
