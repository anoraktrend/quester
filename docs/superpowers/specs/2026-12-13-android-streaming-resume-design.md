# Android streaming pause / resume — design

Date: 2026-12-13
Status: implemented

## Intent

Pause, resume, lock-screen and notification controls must work for Jellyfin
streams on Android without force-killing the app. Desktop and macOS behaviour is
unchanged. Every music stream on Android comes from Jellyfin — nothing is local.

## The bug

On the phone, pausing a streamed track and pressing play again did nothing: the
notification kept saying paused, the transport button flipped back, and the
stream never resumed. Playing a track *into* the app worked; the break was only
ever in the pause → resume cycle, and only on Android.

## Root cause (verified)

Qt 6.11's `AndroidMediaPlayer` backend implements `pause()` on the Java
`MediaPlayer` as *seek to the current position, then pause*. For a local file
that is invisible. For a streamed URL the seek restarts the buffering machinery,
and the backend's own buffering notifications then drive the player:

1. `BUFFERING_START` → the backend emits `PausedState`;
2. `BUFFERING_END` → the backend **replays the pending state it latched during
   the pause**, i.e. pause again;
3. that pause is again a seek → the stream buffers again → back to 1.

logcat on the SM-A326U showed the pair (`Pausing media player.` / `Seeking to
media player position: N`) repeating about nine times a second with the position
frozen, forever. Each replayed `pause()` cancels the `play()` that follows it, so
resume could never win. The published state also flapped Paused/Playing several
times a second, which rebuilt the media notification on every flip.

This is a property of Qt's Android backend plus a network stream, not of
Quester's code, so the fix has to be in how Quester drives that backend.

## Approaches considered

1. **Pause = drop the stream, resume = re-prepare at a remembered position.**
   `stop()` ends the seek/buffer loop deterministically; the position is restored
   with `setPosition()` before `play()`, which Qt applies as a seek once the
   player reports `Prepared`. The media session and the foreground service stay
   alive because Quester still reports *Paused*. Chosen.
2. **Do not pause at all; keep the stream playing with volume 0.** Wasteful on
   mobile data and battery, and "paused" would be a lie that the OS could not
   see. Rejected.
3. **Patch or replace the Qt multimedia plugin** (e.g. an ExoPlayer backend).
   Correct in principle, far outside the scope of an app change. Rejected.
4. **Have Java call `MediaPlayer.pause()` directly, bypassing Qt.** Requires
   reaching into Qt's private plugin state for a player instance Quester does not
   own. Rejected.

## Design

All of it is `#if defined(Q_OS_ANDROID)`; the non-Android path is one line,
unchanged.

**State that only Android uses** (`mediaplayermanager.h`): `m_resumePosition`
(where to land on resume), `m_userPaused` (the user asked for pause, so a
`StoppedState` from the backend is not really a stop), `m_wantPlaying` (the
intent, so a buffering `PausedState` can be recognised as a stall rather than a
pause), `m_recovering` and `m_recoveries`.

- `pause()` — remember `position()`, `stop()` the player, and publish `Paused`
  anyway. `updateState()` maps the resulting `StoppedState` back to `Paused`
  while `m_userPaused`, so the notification and foreground service survive.
- `play()` — if a resume position is pending: `setPosition()`, then `play()`.
  `setSource()` clears the resume point and the recovery budget, so a new track
  never inherits the old one's position.
- `seek()` while paused — store the target instead of seeking a stopped player.
- `updateState()` — while the user wants playback, a `PausedState` that the user
  did not ask for is buffering noise: drop it. This is what stops the transport
  button and the notification from flapping.
- `notifyMediaService()` only fires on a real state change, so the notification
  is not rebuilt per buffering round.

**Stall watchdog.** "Playing" is only real if the position advances. A 2 s tick
watches `m_progressClock`, which `updatePosition()` restarts whenever the position
moves forward; no progress for 12 s (the grace period covers a genuine seek or a
slow start) re-prepares the current source at the last known position. The same
path is used for `NetworkError`, `ResourceError` and `InvalidMedia`. Recovery is
capped at 3 attempts per track (`m_recoveries`, reset by real progress) so a
server that is simply down cannot spin.

**Re-resolution.** Recovery asks `QueueManager::currentPlaybackUrl()` for the URL
rather than reusing the player's: a Jellyfin item id can go stale and a library
sync may have re-mapped the row since it was enqueued. That is a new
`Q_INVOKABLE` on QueueManager built on the existing `resolvePlaybackUrl()`.

**Media session actions.** `mediaservice_android.cpp` gained explicit play (4)
and pause (5) handlers so a notification button cannot be misread as a toggle
when the published state and the intent disagree, plus one log line naming the
action and the state it arrived in — the only way to see this on a device.

## Known cost

Resume re-opens the HTTP stream, so there is a short buffering delay after the
first play-press and Jellyfin sees a new request per resume. That is the price of
not lying to the OS about the paused state; it is bounded, and it is what the
notification already implies.
