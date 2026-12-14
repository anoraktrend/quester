# Last.fm and Wrapped on Android — diagnosis and fixes

Date: 2026-12-13
Status: implemented
Full diagnosis: `/tmp/opencode/lastfm-wrapped-android-findings.md`

## Symptom

Signed in to Last.fm on the phone, and Wrapped came up all zeros with no
Last.fm block — "I logged in and nothing happened".

## What was actually wrong

Four separate things, only two of them Android-shaped:

1. **Nothing was being recorded at all.** `StatisticsManager::logPlay()` and
   `submitPlayingNow()` lost every caller in the `fa79b43` player refactor, so
   `play_history` stayed empty and Wrapped had nothing to draw. Fixed by the
   play-logging wiring in `src/main.cpp`.
2. **Last.fm reads are Pro-gated.** Since 2026-12-01 `user.getRecentTracks` and
   `user.getInfo` answer `403` / error 33 *"Pro Required — The owner of this API
   key must have an active Pro subscription"* for Quester's shipped key. Verified
   live from this tree. Scrobbling and now-playing still work. No amount of
   logging in changes this, on any platform.
3. **The username was never persisted.** It came only from the `auth.getSession`
   response, so after a restart `fetchLastfmStats()` bailed at the username check
   while the settings page still claimed "connected".
4. **The browser hand-off was one-shot.** The pending token lived in a QML
   property, and on Android leaving the app to approve in a browser is exactly
   when the process gets reclaimed — the approval came back to nothing.

## Fixes

**Count a listen when it crosses 30 s, not when it ends.** Last.fm's scrobble
rule is ≥30 s of playback, so the listen is booked the moment it qualifies.
`bookPendingPlay()` writes at most one row per track (`logged` latch), the
`currentMediaChanged` handler ignores a re-prepare of the same URI+title (the
Android stall recovery re-fires it), and flush points are belt-and-braces: a 5 s
creditor tick, `applicationStateChanged` away from active (Android sends no
`aboutToQuit` before SIGKILL), `aboutToFinish`, and `aboutToQuit`.
`submitPlayingNow()` also drops a repeat of the same artist/title inside 15 s.

**Persist the session state.** `lastfmSessionKey`, `lastfmUsername` and
`lastfmPendingToken` all go to `QSettings`; `setLastfmCredentialsInternal()`
writes or removes each alongside the key, so a sign-in survives a kill and a
deauthenticate really clears it.

**Finish the browser round-trip on its own.** `getLastfmToken()` stores the token
and schedules `retryPendingLastfmSession()`: `auth.getSession` every 4 s, 20
tries, and the constructor resumes it after a restart. Coming back from the
browser needs no second button press; `completeLastfmAuthNow()` stays for the
user who wants it immediately. The QML page reads
`StatisticsManager.lastfmPendingToken` instead of holding its own copy.

**Validate what can be validated.** The plan was to confirm the key with
`auth.test` — but `auth.test` itself now returns error 3 *"Invalid Method"* for
this key (verified live), the same per-key method gating as §2. So:
`auth.test` runs only when the user supplies their own API key; with the built-in
key the session is trusted until a real request fails, and `handleLastfmApiError()`
clears it on error 9 ("Invalid session key → Please re-authenticate"). That is a
stricter test than the old `!sessionKey.isEmpty()` check, which could not notice a
revocation at all.

**Say why, in the UI.** Last.fm errors are parsed out of the XML body
(`lastfmErrorCode` / `lastfmErrorMessage`) because HTTP status alone never
explains anything — a `403` may be error 9, 29 or 33. `lastfmStatusMessage` is a
Q property shown on the settings page and, when sign-in succeeded but the history
came back empty, as a warning inside Wrapped. Error 33 gets the honest sentence
about Pro rather than silence.

**Two ways around the gate.**
*Own API key*: `lastfmApiKey` / `lastfmApiSecret` in the settings; stored values
take precedence over the built-in pair and are only written when they differ from
it (the built-in pair no longer gets copied into the user's config). Changing the
pair invalidates the session, because a session key belongs to the key that
authorised it.
*Password sign-in*: `signInLastfmWithPassword()` calls
`auth.getMobileSession`, which is still dispatched for the built-in key (bogus
credentials give error 4, not error 3) and returns both the session key and the
username. This is the only sign-in path with no browser and no callback to lose.
The password is sent once and never stored — only the session key is.

**Report a failed image write.** `generateWrappedImage()` ignored
`img.save()`'s return and always emitted success, so a Wrapped PNG that never
landed produced a cheerful "Saved to:" line. It now returns empty, emits an empty
path, and WrappedView shows an error instead. (Where the file should *go* on
Android is a separate, still-open problem: `PicturesLocation` there is the app's
own external dir, which the Gallery does not index.)

## Deliberately not done

- Publishing Wrapped to the MediaStore gallery, and a share sheet. Needs a Java
  helper; `save()` now at least fails honestly.
- A `quester://` deep link back from the browser. Last.fm's authorize page does
  not redirect to arbitrary schemes, and the auto-retry already covers it.
- Wrapping the scrobble path in `QNetworkReply::ignoreSslErrors` or similar: TLS
  works on the device (verified by a real ListenBrainz 200).
