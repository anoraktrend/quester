# Jellyfin as a Library Source — Design

**Date:** 2026-12-05
**Status:** Draft (pending builder check and owner approval)
**Follows:** brainstorming session 2026-12-05 (owner + agent)

## Intent and Why

Quester is a local-library music player (scan folders → TagLib → SQLite →
QSqlQueryModel-backed views). The owner wants a Jellyfin server to act as a
**library source** so that devices without local music (phones, mobile Linux)
can browse and stream the same collection from home. The Android APK is the
motivating follow-up project; this feature is its prerequisite.

Local folder scanning **remains the primary source**. Jellyfin is a secondary,
**gap-filling remote streaming source**: its catalog merges into the same
library views, but any track that already exists locally resolves to the local
file. The two sources are **mapped by identity**, not shown as parallel lists.

## Goals

1. Sign in to a Jellyfin server (v12-compatible) from Settings.
2. The server's artists, albums, and tracks appear in the existing library
   views (Tracks / Album Grid / Artists / Search) merged with local content —
   no duplicate albums for music that exists in both.
3. Playback resolution per track: local file if present, else stream from
   Jellyfin (`/Audio/{id}/stream?static=true`).
4. A stable **mapping** between Jellyfin item ids and local track rows, so a
   track that exists in both worlds is one row with one play history.
5. Cover art from `/Items/{id}/Images/Primary` for streaming-only rows.
6. Queue, playlists, Wrapped, statistics, and scrobbling work identically for
   streamed tracks.
7. Desktop behavior with Jellyfin disabled is byte-for-byte today's behavior.

## Non-Goals (v1)

- **Download-to-local** from Jellyfin (offline playback). The schema and
  resolution rule are designed so a streaming row can later gain a
  `file_path` and become a mapped local row, but the download feature itself
  is Phase 2. *(Confirmed by owner.)*
- **Playstate write-back** to Jellyfin (reporting play start/progress/stop,
  played/favorite state, playlist round-trip via `POST /Playlists`). Phase 2;
  v1 is a read-only client.
- **Server-side reads beyond catalog + covers** — Jellyfin-side playlists in
  the Playlists view, `UserData` (favorites, server play counts), and artist
  images each add merge/conflict rules and sync surface; they join
  write-back in Phase 2. *(Confirmed by owner: v1 reads catalog + covers
  only.)*
- Multiple servers, multiple users, guest sessions.
- Transcoding: direct play (`static=true`) only; unplayable codecs are logged,
  not transcoded.
- The Android APK (separate follow-up project).

## Anti-Goals (would make this a failure)

- Duplicating albums that exist both locally and on Jellyfin.
- Breaking the existing local-library flow, its statistics, or its CI.
- Storing credentials insecurely beyond the app's existing QSettings practice.

## Constraints (verified against jellyfin.helltop.net, Jellyfin 12.0.0)

These were verified with curl against the owner's server on 2026-12-02
(work in the "Twelve" client); treat them as ground truth:

- `/Users/AuthenticateByName` **requires** the
  `Authorization: MediaBrowser Client="…", Device="…", DeviceId="…", Version="…"`
  header — without it the server returns 400.
- `?api_key=<token>` query parameters no longer authenticate (401); `Bearer`
  also 401. Authenticated requests must carry
  `Authorization: MediaBrowser … Token="<token>"`.
- Working endpoints: `/System/Info/Public`, `/UserViews`, `/Items`
  (Audio / MusicAlbum), `/Artists`, `/Genres`, `/Items/Suggestions`,
  `POST /Playlists` (GET returns 405), `/Audio/{id}/lyrics` (404 when absent),
  `/Audio/{id}/stream?static=true` (supports range requests, 206),
  `/Items/{id}/Images/Primary`.
- **Playback header limitation:** `QMediaPlayer::setSource(QUrl)` cannot carry
  the MediaBrowser token header. The owner's server currently allows
  **anonymous** stream/artwork access, so v1 plays plain HTTPS URLs. A
  header-carrying path (`setSource(QNetworkRequest)` where backends support
  it, or another mechanism) is the robustness follow-up; the design must not
  hard-code assumptions that anonymous access is guaranteed.
- The owner's library is a few thousand tracks — a full-catalog sync is
  acceptable; incremental sync is an optimization, not a requirement.

## Approaches Considered

**A. Jellyfin mirrors into the existing SQLite library (chosen, with
refinement).** A `JellyfinClient` upserts the server catalog into
`LibraryDatabase`. Refined during brainstorming from "sync into DB" to the
owner's requirement: **map jellyfin ids to local ids** and stream only what
the local library lacks. Precedent: the owner's NMP client uses this exact
architecture (`JellyfinClient.syncLibrary()` chaining
artists → albums → covers → tracks, `jellyfin_id` + `file_path` uniqueness,
stream-by-default, models refreshing on `libraryChanged` preserving filters).

**B. Native REST-backed models beside the SQL ones.** Rejected: search,
filter, statistics, Wrapped, and playlists would all need REST
reimplementations, and every view churns.

**C. Per-device source selection (Local XOR Jellyfin).** Rejected: the owner
wants a merged library with identity mapping, since local libraries may
contain tracks downloaded from Jellyfin.

**Coexistence strategy within A** — always-merge with identity mapping was
chosen over (1) per-device source toggles and (2) a visible source picker:
the owner explicitly wants Jellyfin's library as a remote streaming source
that fills holes, with `jellyfin_id ↔ local id` mapping.

## Decided Design

### Identity and data model

- One `tracks` table continues to back all models. Add nullable columns:
  `jellyfin_id TEXT` (unique where present) and `jellyfin_server TEXT`.
- Three row states:
  - **Local:** `file_path` set, no `jellyfin_id` — today's rows.
  - **Mapped:** `file_path` set **and** `jellyfin_id` set — downloaded or
    matched tracks; plays from the file.
  - **Streaming:** `file_path` NULL, `jellyfin_id` set — gap-filled from
    Jellyfin; plays from the server.
- **SQLite rule carried over from NMP:** optional string columns must bind
  NULL, never empty strings (both columns are UNIQUE; two empty strings
  collide and silently break multi-row upserts).
- Track identity for stats/playlists should be the row id (not the path);
  the builder must verify how statistics and playlist storage reference
  tracks today and adapt if they key on path.

### Matching rule (dedupe / linking)

When a Jellyfin track item is synced:

1. If a local row already carries this `jellyfin_id` → update in place.
2. Else try to link to an existing local row:
   - MusicBrainz track id match (Jellyfin `ProviderIds` ↔ local
     `musicBrainzTrackId`), falling back to
   - normalized (album artist, album, track number, title) within an album
     matched by (album artist, album) — or MusicBrainz album id where both
     sides have one. Normalization: trim + casefold; the builder may refine.
3. Match found → set `jellyfin_id` (+ `jellyfin_server`) on the **local** row;
   never duplicate it.
4. No match → insert a **streaming row** (`file_path` NULL).
5. Items absent from the server on later syncs: remove **streaming-only**
   rows; mapped/local rows always survive (the file exists locally).

Albums/artists follow the same principle at their level: prefer linking to
existing local album/artist rows; create streaming-only entries only when the
album (and its tracks) exist nowhere locally.

### Lifecycle rulings (builder check, settled)

- **Mapped row whose local file disappears** (deleted locally, or dropped
  from the scan): it **demotes to streaming** — `file_path` clears,
  `jellyfin_id` and all play history survive. The scanner must **never
  delete a row carrying a `jellyfin_id`**; today's delete-on-rescan sweep
  (`removeTracksNotInPaths`) applies only to pure-local rows, so
  Jellyfin-disabled desktop behavior is unchanged. *(Owner-endorsed intent:
  the remote copy keeps the track alive.)*
- **A track must never exist as both a local row and a streaming row.** If a
  file for an already-streaming track appears via a later scan (not via the
  Phase-2 download flow), reconciliation converges the state: the local row
  is stamped with the `jellyfin_id`, the streaming row is folded into it,
  and history/playlist references follow the surviving local row.
  Reconciliation runs after scans and after syncs; the exact trigger points
  and matching reuse are the builder's.
- **Unmatched Jellyfin tracks inside a matched album** still insert as
  streaming rows, but **inherit the local album's grouping fields**
  (album artist, year, MusicBrainz album id) so the album views group them
  into the same tile — a duplicate album tile for partially-matched albums
  is a defect, not a tolerated state. A genuinely new album (no local
  counterpart) gets its own tile, which is gap-filling working as intended.
- **Credentials:** the access token **and** the password are persisted in
  QSettings (plaintext accepted, matching the app's existing QSettings
  practice and the NMP precedent) so that silent re-authentication on 401
  and startup sync with a restored session actually work.

### Sync engine (`JellyfinClient`, new class)

- QNetworkAccessManager-based; credentials in QSettings group `jellyfin`
  (server URL, username, access token, persisted DeviceId per install).
- Login via `AuthenticateByName`; every request carries the MediaBrowser
  authorization header with token; on 401, re-authenticate once.
- Sync chain (NMP-shaped): `/UserViews` (music libraries) → artists →
  albums → covers → tracks, paginated (`/Items?startIndex=&limit=`);
  upserts are idempotent.
- Cover art for streaming rows flows through `CoverArtProvider`
  (`/Items/{id}/Images/Primary`), cached like other remote art.
- Triggers: after successful sign-in, on startup when a session is restored
  (short delay), and a manual "Sync now" button in Settings.
- Emits a library-changed signal; models refresh preserving their filters.

### Playback resolution

- One resolver on the play path (QueueManager / MediaPlayerManager): a queued
  track resolves to its local file URL when `file_path` is set and the file
  exists; otherwise to `{server}/Audio/{jellyfin_id}/stream?static=true`.
- `QueueItem` already holds `{QUrl, metadata}` and `QMediaPlayer` plays HTTPS
  natively — no playback-engine rewrite.
- The visualizer is unaffected (it taps system audio, not the player).
- MPRIS is Linux-only today and keeps working against the resolved track.

### Settings UI

New Jellyfin section: server URL, username, password, Connect/Disconnect,
sync status + "Sync now". No source toggles in v1 (always-merge).

### Disconnect and visibility

**Disconnect never deletes data** *(owner ruling)*: streaming-only rows stay
in the database with their history, mappings, and playlist membership — but
they **visibly disappear from all views** while no session is active. A
connection-state filter (streaming rows shown only when a session is active)
drives this; reconnecting makes everything reappear without any resync.
Mapped and local rows are always visible and playable. How hidden streaming
rows are treated during queue restore while disconnected is left to the
builder (hide or skip, consistently).

## Left to the Builder

- Exact schema DDL + migration of existing databases (safe upgrade, keep
  local rows and history intact).
- Threading model for sync + DB writes (QNAM is async; DB upserts should not
  stall the UI thread; follow existing LibraryDatabase conventions).
- Pagination sizes, request shaping, error surfacing in the UI (offline
  server, bad credentials, partial sync).
- Whether statistics/playlist storage needs re-keying from path to row id
  (see data model section).
- Any UI affordance distinguishing streaming rows (may be none in v1).
- Verifying the anonymous-streaming assumption and choosing the header-
  capable playback mechanism for the follow-up.

## Phase 2 (explicitly deferred, designed-for)

- Download-to-local (streaming row gains `file_path` → becomes mapped).
- Playstate/favorite/playlist write-back to Jellyfin.
- Offline mode and mobile packaging (the APK project, next).
