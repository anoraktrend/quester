# Jellyfin Library Source Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Quester merges a Jellyfin server's music catalog into its existing SQLite library as a gap-filling remote streaming source — local files stay primary, unmatched catalog items become streaming rows, and every track carries a stable `jellyfin_id` ↔ row mapping.

**Architecture:** One new class `JellyfinClient` (in `QuesterLibrary`) authenticates and paginates through `/Users/{userId}/Items`, upserting tracks into `LibraryDatabase` via new jellyfin-aware primitives (link-to-local by MusicBrainz id or normalized tags, else insert a streaming row with NULL `file_path`). Playback resolves per-track at play time in `QueueManager` (local file if present, else `/Audio/{id}/stream?Static=true`). Disconnecting hides streaming rows via a connection-state filter; it never deletes them. Reference implementations studied: NMP (architecture), Sung (v12 protocol + fake-server test pattern), Finamp (protocol details).

**Tech Stack:** Qt 6.8 (Core, Sql, Network, Test), SQLite (`PRAGMA user_version` migrations), QTest, existing QNAM patterns in `src/library/musicbrainzlookup.cpp`.

**Spec:** `docs/superpowers/specs/2026-12-05-jellyfin-library-source-design.md`

## Global Constraints

- C++23, Qt ≥ 6.8, CMake ≥ 3.22. QSettings org/app is `("Quester", "Quester")` everywhere; jellyfin keys live under `jellyfin/…`.
- Jellyfin 12 auth (verified against jellyfin.helltop.net v12.0.0): every request carries `Authorization: MediaBrowser Client="Quester", Device="…", DeviceId="…", Version="1.0.0"[, Token="…"]`. `AuthenticateByName` 400s without the Client/Device/DeviceId/Version part. **Never use `api_key`/`ApiKey` query parameters — they return 401.** (NMP's `getStreamUrl` predates this — do NOT copy it.)
- Stream endpoint: `{server}/Audio/{itemId}/stream?Static=true` (range-capable, 206). Image endpoint: `{server}/Items/{itemId}/Images/Primary`.
- Optional string columns bind **NULL, never empty strings** — `jellyfin_id` and `file_path` are UNIQUE and two empty strings collide (NMP lesson).
- The local scanner must **never delete** a row carrying `jellyfin_id` (design doc lifecycle ruling).
- v1 scope: catalog + covers, streaming only. No downloads, no write-back, no server playlists/favorites/artist images.
- With Jellyfin unconfigured, all existing behavior is unchanged (byte-for-byte desktop constraint).
- Non-ASCII characters in header values are replaced with `_` (Finamp lesson — device names can contain any script).

## Review Focus

The failure modes most likely to bite a real user, each pinned by a test in its owning task:

1. **Empty optional strings bound as `""` collide on the UNIQUE `jellyfin_id`/`file_path` columns** and silently break multi-row upserts — a user expects a whole-library sync, not a truncated one. Pinned: Task 2, `insertsStreamingRowsWithNullPathAndRejectsDuplicateJellyfinId`.
2. **Table-rebuild migration run with foreign keys ON wipes `playlist_tracks`** (FK cascade) — a user expects their playlists to survive an app update. Pinned: Task 1, `migratesV2DatabasePreservingRowsAndPlaylists`.
3. **Re-syncing an unchanged catalog duplicates rows** — a user expects pressing "Sync now" twice to change nothing. Pinned: Task 4, `resyncIsIdempotent`.
4. **Playing a restored-queue streaming track while disconnected** — a user expects a clean error signal, not a crash or a hang. Pinned: Task 6, `resolverReturnsStreamUrlForJellyfinScheme` + graceful `errorOccurred` path (manual verify, Task 8).
5. **Hostile inputs to auth/URL builders** — non-ASCII device names corrupt the auth header; trailing-slash/path-suffixed server URLs corrupt endpoint joins. A user expects sign-in to work anyway. Pinned: Task 3, `mediaBrowserHeaderSanitizesNonAscii` + `buildStreamUrlHandlesTrailingSlashAndBasePath`.

---

### Task 1: Test harness + schema v3 migration

**Files:**
- Create: `tests/CMakeLists.txt`
- Create: `tests/test_librarydatabase.cpp`
- Modify: `CMakeLists.txt` (root — add `enable_testing()` + `add_subdirectory(tests)` after the gist subdirectory block, ~line 136)
- Modify: `src/library/librarydatabase.h` (Track struct, `CURRENT_SCHEMA_VERSION`, new-members block below)
- Modify: `src/library/librarydatabase.cpp` (`createTables` ~line 89, `createViews` ~line 269, `runMigrations` ~line 319)

**Interfaces:**
- Consumes: existing `LibraryDatabase::initialize(dbPath)`, `upsertTrack`, `runMigrations` (protected), `createIndexes`/`createViews` (protected).
- Produces: `LibraryDatabase::CURRENT_SCHEMA_VERSION == 3`; `Track` gains `QString jellyfinId; QString jellyfinServer;`; `tracks` table has nullable `file_path` + `jellyfin_id TEXT UNIQUE` + `jellyfin_server TEXT`; `albums`/`artists`/`genres` views gain a `jellyfin_only` column (`COUNT(*) = SUM(CASE WHEN file_path IS NULL THEN 1 ELSE 0 END)`); `trackFromQuery`/`trackToMap` round-trip the new fields. All later tasks rely on this schema.

- [ ] **Step 1: Write the failing tests** in `tests/test_librarydatabase.cpp` (QtTest, `QTEST_GUILESS_MAIN`):

```cpp
// Helper: build a v2-era database file with the OLD schema, then migrate.
void createV2Database(const QString &path); // executes the pre-v3 CREATE TABLE tracks
                                            // (file_path TEXT UNIQUE NOT NULL, no jellyfin
                                            // columns), the playlists + playlist_tracks DDL,
                                            // inserts 2 tracks + 1 playlist + 1 playlist_tracks
                                            // row, sets PRAGMA user_version = 2

private slots:
    void freshDatabaseIsV3();          // initialize(tmp + "/a.db") → schemaVersion()==3;
                                       // INSERT INTO tracks (title, jellyfin_id, jellyfin_server)
                                       // VALUES ('T','jf1','https://s') works
    void multipleNullPathRowsAllowed(); // two streaming-style rows (NULL file_path) coexist
    void duplicateJellyfinIdRejected(); // raw INSERT with same jellyfin_id fails
    void migratesV2DatabasePreservingRowsAndPlaylists(); // createV2Database(path);
                                       // LibraryDatabase db; db.initialize(path);
                                       // → schemaVersion()==3, both tracks readable via
                                       // getTrackByPath with all old fields intact,
                                       // playlistTracks playlist row still joined (getPlaylistTracks
                                       // via PlaylistManager or direct SQL COUNT==1)
    void trackRoundTripsJellyfinFields(); // upsertTrack with jellyfinId/jellyfinServer set →
                                       // getTrackByPath returns them; trackToMap contains
                                       // "jellyfinId" key
    void viewsExposeJellyfinOnly();    // insert 1 local + 1 streaming track in the same album and
                                       // a second album with only streaming tracks →
                                       // SELECT jellyfin_only FROM albums (via the public m_db)
                                       // returns 0 for the mixed album, 1 for the streaming-only one
```

- [ ] **Step 2: Wire the harness** — root `CMakeLists.txt` after `add_subdirectory(vendor/gist)`:

```cmake
enable_testing()
add_subdirectory(tests)
```

`tests/CMakeLists.txt`:

```cmake
find_package(Qt6 REQUIRED COMPONENTS Test Sql)
add_executable(test_librarydatabase test_librarydatabase.cpp)
target_link_libraries(test_librarydatabase PRIVATE Qt6::Test Qt6::Sql QuesterLibrary)
target_include_directories(test_librarydatabase PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME test_librarydatabase COMMAND test_librarydatabase)
```

- [ ] **Step 3: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build -R test_librarydatabase --output-on-failure`
Expected: FAIL (no jellyfin columns; `CURRENT_SCHEMA_VERSION` is 2).

- [ ] **Step 4: Implement the migration.** In `librarydatabase.cpp`:
  - `createTables()`: `file_path TEXT UNIQUE` (drop `NOT NULL`), append `jellyfin_id TEXT UNIQUE`, `jellyfin_server TEXT` after `date_modified`.
  - `Track` struct + `trackFromQuery`/`trackToMap`/`upsertTrack` (INSERT and UPDATE column lists) gain the two fields.
  - `createViews()`: append `COUNT(*) = SUM(CASE WHEN file_path IS NULL THEN 1 ELSE 0 END) AS jellyfin_only` to the `albums`, `artists`, and `genres` view SELECTs.
  - `runMigrations()`: after the existing v2 block, when `user_version < 3` rebuild the table — **exactly this order** (FK safety, SQLite alter-table recipe):

```sql
PRAGMA foreign_keys = OFF;   -- set BEFORE BEGIN; SQLite ignores the pragma inside a txn
BEGIN IMMEDIATE;
CREATE TABLE tracks_new ( /* v3 definition, identical column order + jellyfin columns */ );
INSERT INTO tracks_new (id, file_path, …, date_modified)
       SELECT id, file_path, …, date_modified FROM tracks;
DROP TABLE tracks;
ALTER TABLE tracks_new RENAME TO tracks;
COMMIT;
PRAGMA foreign_key_check;    -- assert empty result set, else rollback + databaseError
```

  Then call `createIndexes()` (the rebuild orphans every index) and set `PRAGMA user_version = 3`. Also reorder `initialize()` (cpp:55–58) to `createTables → runMigrations → createIndexes → createViews` so a migrated schema always gets its indexes/views last.

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build -R test_librarydatabase --output-on-failure`
Expected: PASS (all 6)

- [ ] **Step 6: Commit**

```bash
git add tests/ src/library/librarydatabase.h src/library/librarydatabase.cpp CMakeLists.txt
git commit -m "feat(library): schema v3 — nullable file_path, jellyfin identity columns, jellyfin_only view columns"
```

---

### Task 2: Jellyfin row primitives in LibraryDatabase

**Files:**
- Modify: `src/library/librarydatabase.h` (new-methods block)
- Modify: `src/library/librarydatabase.cpp`
- Modify: `tests/test_librarydatabase.cpp`

**Interfaces:**
- Consumes: Task 1 schema.
- Produces (all later tasks, exact signatures):

```cpp
std::optional<Track> getTrackByJellyfinId(const QString &jellyfinId) const;
std::optional<qint64> findLocalTrackForJellyfinItem(
        const QString &title, const QString &album, const QString &albumArtist,
        const QString &artist, int trackNumber, const QString &musicBrainzTrackId) const;
bool linkJellyfinTrack(qint64 trackId, const QString &jellyfinId, const QString &jellyfinServer);
std::optional<qint64> insertStreamingTrack(const Track &track);   // inherits album grouping
bool updateStreamingTrack(const Track &track);                    // by jellyfin_id
int removeStaleStreamingTracks(const QStringList &jellyfinIdsToKeep);
int reconcileJellyfinTracks();                                    // emits libraryChanged if it merged
void setJellyfinVisible(bool visible);                            // default true
bool jellyfinVisible() const;
void notifyLibraryChanged();
QStringList getAllTrackFilePaths() const;   // existing — now excludes NULL paths
public signal: void libraryChanged();
public signal: void jellyfinVisibilityChanged();
```

Semantics the implementer must not improvise:
- `findLocalTrackForJellyfinItem` considers only rows with `file_path IS NOT NULL AND jellyfin_id IS NULL`: first `musicbrainz_trackid = :mbid` (when non-empty); fallback `TRIM(title) = TRIM(:title) COLLATE NOCASE AND TRIM(album) = TRIM(:album) COLLATE NOCASE AND (:trackNumber = 0 OR track_number = :trackNumber) AND (TRIM(COALESCE(NULLIF(album_artist,''), artist)) = TRIM(:albumArtist) COLLATE NOCASE OR TRIM(artist) = TRIM(:artist) COLLATE NOCASE)` — `LIMIT 1`, ordered `ORDER BY id`.
- `insertStreamingTrack` inserts with `file_path = NULL` and, when a local album exists (`TRIM(album) = TRIM(:album) COLLATE NOCASE` and album-artist/artist match as above, `file_path IS NOT NULL`, `LIMIT 1`), **inherits** its `album_artist`, `year`, `musicbrainz_albumid`, `musicbrainz_albumartistid` over the item-provided values. Binds NULL for absent `jellyfin_id`/`file_path` — never `""`. Emits no per-track signals.
- `updateStreamingTrack` updates only metadata columns (title, artist, album, duration, track_number, disc_number, year, album_artist, genre, musicbrainz_*), never `file_path`, `cover_art_path`, `play_count`, `last_played`, `skip_count`, `rating`, `jellyfin_id`.
- `removeStaleStreamingTracks` deletes only rows with `file_path IS NULL AND jellyfin_id NOT NULL AND jellyfin_id NOT IN (keep-list)`; local/mapped rows are unreachable by construction.
- `reconcileJellyfinTracks`: for each streaming row S, `findLocalTrackForJellyfinItem` with S's fields; on hit L: `UPDATE tracks SET jellyfin_id = S.jellyfin_id, jellyfin_server = S.jellyfin_server WHERE id = L.id AND jellyfin_id IS NULL`; `UPDATE playlist_tracks SET track_id = L.id WHERE track_id = S.id`; `play_count`/`last_played` on L become `MAX(L, S)`; `DELETE FROM tracks WHERE id = S.id`. Emits `libraryChanged()` once if anything merged.
- `notifyLibraryChanged()` emits `libraryChanged()`; it does not touch per-track signals.
- `setJellyfinVisible` stores the flag, emits `jellyfinVisibilityChanged()` **only on change**.

- [ ] **Step 1: Write the failing tests** (append to `tests/test_librarydatabase.cpp`):

```cpp
private slots:
    void linksLocalTrackByMusicBrainzId();      // local row with musicbrainz_trackid='mb1';
                                                // findLocal…(…, "mb1") → its id; linkJellyfinTrack
                                                // → getTrackByJellyfinId returns that row, file intact
    void linksLocalTrackByNormalizedFallback(); // local row 'HANNYA'/'浮遊空間' track 7, item passed
                                                // with different case/whitespace → matched
    void insertsStreamingRowWithNullPathAndRejectsDuplicateJellyfinId();
    void insertsStreamingRowInheritingAlbumGrouping(); // local album (album_artist='亜蘭知子',
                                                // year=1984, musicbrainz_albumid='mba1');
                                                // streaming track same album/artist, item year=0,
                                                // no MB ids → row inherits all three
    void updateStreamingTrackPreservesFileAndHistory(); // mapped row play_count=5 →
                                                // updateStreamingTrack → file_path + play_count intact
    void removeStaleStreamingTracksSparesLocalAndMapped();
    void reconcileFoldsStreamingRowIntoLaterLocalRow(); // streaming row (play_count 3, in playlist)
                                                // + local row same tags → after reconcile:
                                                // local has jellyfin_id, play_count==3,
                                                // playlist_points_to local, streaming gone, returns 1
    void visibilityFlagFiltersTrackQueries();   // setJellyfinVisible(false) → getAllTracks skips
                                                // streaming rows; searchTracks too; true → included
```

- [ ] **Step 2: Run to verify failure** — `ctest --test-dir build -R test_librarydatabase --output-on-failure` → FAIL (methods don't exist).
- [ ] **Step 3: Implement** per the semantics block above. All query methods that return rows (`getAllTracks`, `searchTracks`, `getTracksByArtist`, `getAlbumsByArtist`, `getTracksByAlbum`, `getAllGenres`) append the visibility clause — `""` when `jellyfinVisible()`, `" AND file_path IS NOT NULL"` otherwise — as their last WHERE conjunct.
- [ ] **Step 4: Run to verify pass** (same command) → PASS.
- [ ] **Step 5: Commit**

```bash
git add tests/test_librarydatabase.cpp src/library/librarydatabase.h src/library/librarydatabase.cpp
git commit -m "feat(library): jellyfin row primitives — linking, streaming rows, reconciliation, visibility"
```

---

### Task 3: JellyfinClient core — auth, headers, URLs, item parsing

**Files:**
- Create: `src/library/jellyfinclient.h`
- Create: `src/library/jellyfinclient.cpp`
- Create: `tests/fakeserver.h` (QTcpServer-based scripted HTTP stub, Sung `tests/jellyfin_protocol_test.cpp` pattern)
- Create: `tests/test_jellyfinclient.cpp`
- Modify: `tests/CMakeLists.txt` (add `test_jellyfinclient` executable: links `Qt6::Test Qt6::Network Qt6::Sql QuesterLibrary`, include dir `src`, `add_test`)
- Modify: `CMakeLists.txt` (QuesterLibrary sources += `src/library/jellyfinclient.cpp`, `src/library/jellyfinclient.h` — mirror the `gistaudioanalyzer.h` listing pattern, lines 182–189)

**Interfaces:**
- Consumes: Task 2 primitives (only used from Task 4 on).
- Produces (Tasks 4, 6, 7, 8 rely on these — exact):

```cpp
struct JellyfinItem {
    QString id, name, type;             // type: "MusicAlbum" | "Audio"
    QString albumId, parentId;          // Jellyfin item ids
    QString albumName, artistName, albumArtistName;
    int trackNumber = 0, discNumber = 0, productionYear = 0;
    qint64 runTimeTicks = 0;            // 100ns ticks; duration ms = ticks / 10000
    QString genre;                      // first genre
    QString imageTag;                   // ImageTags.Primary
    QVariantMap providerIds;            // MusicBrainzTrack, MusicBrainzAlbum, MusicBrainzArtist,
                                        // MusicBrainzAlbumArtist, MusicBrainzReleaseGroup
};

class JellyfinClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectionChanged)
    Q_PROPERTY(bool syncing READ syncing NOTIFY syncingChanged)
    Q_PROPERTY(QString username READ username NOTIFY connectionChanged)
public:
    explicit JellyfinClient(LibraryDatabase *database, QObject *parent = nullptr);
    Q_INVOKABLE void connectToServer(const QString &serverUrl, const QString &username, const QString &password);
    Q_INVOKABLE void disconnectFromServer();
    Q_INVOKABLE void syncLibrary();
    bool connected() const; bool syncing() const; QString username() const; QString serverUrl() const;
    static QByteArray mediaBrowserHeader(const QString &deviceId, const QString &deviceName,
                                         const QString &version, const QString &token);
    static QUrl buildStreamUrl(const QString &serverUrl, const QString &itemId);
    static QUrl buildImageUrl(const QString &serverUrl, const QString &itemId);
    static QVector<JellyfinItem> parseItems(const QJsonArray &items);
    static QString normalizeKey(const QString &value);   // trimmed + casefolded
signals:
    void connectionChanged(); void syncingChanged();
    void syncStarted(); void syncProgress(int done, int total);
    void syncFinished(bool success, const QString &error);
private slots / privates: authenticateAndThen(std::function<void(bool,QString)>),
    handleReply(QNetworkReply*, std::function<void(const QJsonDocument&)>),
    requestAlbums(), fetchNextCover(), requestTracks(), finishSync(bool, QString),
    loadSettings(), saveSettings();
    QNetworkAccessManager m_network; LibraryDatabase *m_db;
    QString m_serverUrl, m_username, m_password, m_token, m_userId, m_deviceId, m_deviceName;
    bool m_connected = false, m_syncing = false, m_reauthenticating = false;
    quint64 m_generation = 0; int m_itemsFetched = 0;
};
```

Hard rules for the implementer:
- `mediaBrowserHeader` output: `MediaBrowser Client="Quester", Device="<deviceName>", DeviceId="<deviceId>", Version="1.0.0"` + `, Token="<token>"` when token non-empty. **Every byte of every value passes through the non-ASCII sanitizer** (`[^\x00-\x7F]` → `_`, Finamp pattern).
- `buildStreamUrl("https://jf.example.org/", "abc123")` → `https://jf.example.org/Audio/abc123/stream?Static=true`. Built with `QUrl` + `QUrlQuery` (no string concatenation of query parts). **No `api_key`/`ApiKey` parameter, ever.**
- `buildImageUrl` → `{server}/Items/{id}/Images/Primary?maxWidth=500&quality=90`.
- `authenticateAndThen`: POST `{server}/Users/AuthenticateByName` body `{"Username": …, "Pw": …}`, header without token; on success read `AccessToken`, `User.Id`, `User.Name`, persist QSettings `jellyfin/serverUrl`, `jellyfin/username`, `jellyfin/password`, `jellyfin/token`, `jellyfin/userId`, set `m_connected`, emit `connectionChanged`, then run the continuation.
- `handleReply`: on HTTP 401 with a stored password and `!m_reauthenticating` → set the flag, re-authenticate, re-issue the original request once; clear the flag. On other errors → fail the continuation with `reply->errorString()`.
- `connectToServer` = store credentials + `authenticateAndThen(...)`; on success → `syncLibrary()`. `disconnectFromServer` = clear token from settings, `m_connected = false`, emit `connectionChanged` (row-hiding flows from Task 7 wiring; no deletion).
- Constructor: `loadSettings()`; `m_deviceId` from QSettings `jellyfin/deviceId` or a new `QUuid::createUuid()`; `m_deviceName = QSysInfo::prettyProductName()`. **No sync on construction** (main.cpp schedules it — Task 8).

- [ ] **Step 1: Write the failing tests** (`tests/test_jellyfinclient.cpp`, plus `tests/fakeserver.h`):

```cpp
// fakeserver.h: QTcpServer on 127.0.0.1, queued scripted responses; records
// (path, authorization-header) pairs of every request. API:
//   void enqueue(int httpStatus, QByteArray jsonBody);
//   QList<QPair<QString, QByteArray>> requests() const;  // path + auth header
//   QString baseUrl() const;                             // http://127.0.0.1:<port>

private slots:
    void mediaBrowserHeaderFormat();     // contains Client="Quester", DeviceId, Version="1.0.0";
                                         // token present → `, Token="tok"`; absent → no "Token"
    void mediaBrowserHeaderSanitizesNonAscii();  // deviceName "CachyOS 🎵 Linux" → no byte >0x7F
                                         // remains; "CachyOS _ _ Linux" shape
    void buildStreamUrlHandlesTrailingSlashAndBasePath();
                                         // ("https://jf.example.org/jf/", "abc") →
                                         // https://jf.example.org/jf/Audio/abc/stream?Static=true;
                                         // result contains no "api_key"
    void buildImageUrlShape();           // …/Items/abc/Images/Primary?maxWidth=500&quality=90
    void parseItemsMapsProviderIdsAndTicks();  // sample Audio item JSON: Id, Name, AlbumId,
                                         // IndexNumber 7, RunTimeTicks, ProductionYear,
                                         // ProviderIds.MusicBrainzTrack='mbt1' → fields populated
    void authenticatePersistsCredentials();   // fake server: POST /Users/AuthenticateByName →
                                         // {"AccessToken":"tok1","User":{"Id":"u1","Name":"lucy"}}
                                         // → connected()==true, QSettings jellyfin/token=="tok1"
    void syncTriggersAfterConnect();          // fake: authenticate + /UserViews + /Items pages →
                                         // syncing transitions observed; finish signal emitted
```

- [ ] **Step 2: Run to verify failure** — `ctest --test-dir build -R test_jellyfinclient --output-on-failure` → FAIL.
- [ ] **Step 3: Implement** `JellyfinClient` + fake server per the hard rules. QSettings in tests: set `QCoreApplication::setOrganizationName/SetApplicationName` in the test's `init()` to isolate, or point `XDG_CONFIG_HOME` at a `QTemporaryDir` (Sung pattern).
- [ ] **Step 4: Run to verify pass** → PASS.
- [ ] **Step 5: Commit**

```bash
git add src/library/jellyfinclient.h src/library/jellyfinclient.cpp tests/ CMakeLists.txt
git commit -m "feat(library): JellyfinClient core — v12 auth, header sanitization, URL builders, item parsing"
```

---

### Task 4: Sync engine — albums → covers → tracks

**Files:**
- Modify: `src/library/jellyfinclient.h/.cpp`
- Modify: `tests/test_jellyfinclient.cpp` (+ extend `tests/fakeserver.h` to route on query strings)

**Interfaces:**
- Consumes: Task 2 primitives; Task 3 `parseItems`/`createRequest`.
- Produces: working `syncLibrary()`; `syncStarted/syncProgress/syncFinished` signals; catalog rows in `LibraryDatabase` (streaming + linked local); covers cached at `<QStandardPaths::GenericCacheLocation>/jellyfin-covers/<albumId>` with `tracks.cover_art_path` set on that album's streaming rows (never overwriting a mapped/local row's existing `cover_art_path`).

Sync order (deviation from the NMP chain is deliberate — Quester has no artist/album tables, they are SQL views over `tracks`):
1. `requestAlbums()`: `/Users/{userId}/Items?IncludeItemTypes=MusicAlbum&Recursive=true&Fields=ProductionYear,Genres,ProviderIds,AlbumArtists&Limit=500&StartIndex=N`, looping on `TotalRecordCount`. Track covers are derived from album items (`imageTag`).
2. `fetchNextCover()`: for each album, GET `buildImageUrl` (via `handleReply` so auth applies); write bytes to the cache path; record `albumId → coverPath`. Missing/failed covers are non-fatal (log via `qWarning`, continue).
3. `requestTracks()`: `IncludeItemTypes=Audio&Recursive=true&Fields=RunTimeTicks,IndexNumber,ParentIndexNumber,ProductionYear,Genres,ProviderIds,Album,AlbumArtists,ArtistItems&Limit=500&StartIndex=N`, looping. For each item, wrapped in one `m_db->transaction()` … `commit()` per page:
   - `getTrackByJellyfinId(id)` → hit: refresh metadata fields and `updateStreamingTrack` (works for mapped rows too — preserves file/history).
   - else `findLocalTrackForJellyfinItem(...)` → hit: `linkJellyfinTrack(localId, id, serverUrl)`.
   - else `insertStreamingTrack(...)` (grouping inheritance happens inside the primitive).
4. `removeStaleStreamingTracks(idsSeen)`; `reconcileJellyfinTracks()`; `notifyLibraryChanged()`; `finishSync(true)`.
- Every page request carries `m_generation`; a stale reply is dropped. `syncLibrary()` no-ops when `!m_connected || m_syncing`.

- [ ] **Step 1: Write the failing tests** (fake server now routes on `IncludeItemTypes` and `StartIndex`):

```cpp
private slots:
    void syncPopulatesCatalogWithStreamingRows();   // fake serves 1 album + 2 Audio items
                                                    // (one with ProviderIds) → after syncFinished:
                                                    // 2 rows via getTrackByJellyfinId, streaming rows
                                                    // have NULL file_path, MB-linked track row is the
                                                    // pre-inserted local one, cover file exists on disk
    void resyncIsIdempotent();                      // run syncLibrary() twice against the same fake
                                                    // catalog → row count unchanged, play_count intact
    void syncRemovesStaleStreamingRows();           // second sync's catalog omits one previously
                                                    // synced item → its streaming row is gone; the
                                                    // mapped row for the other stays
    void syncInheritsAlbumGroupingFields();         // album exists locally with year 1984 + MBID;
                                                    // unmatched item in that album → streaming row
                                                    // carries year 1984 + local MBID (same album tile)
    void reauthenticatesOnceOn401();                // fake: first /Items request → 401, then 200
                                                    // after AuthenticateByName → sync succeeds,
                                                    // exactly one re-authentication in requests()
```

- [ ] **Step 2: Run to verify failure** — `ctest --test-dir build -R test_jellyfinclient --output-on-failure` → FAIL.
- [ ] **Step 3: Implement** the chain per the order above.
- [ ] **Step 4: Run to verify pass** → PASS.
- [ ] **Step 5: Commit**

```bash
git add src/library/jellyfinclient.h src/library/jellyfinclient.cpp tests/
git commit -m "feat(library): Jellyfin sync engine — paginated albums/covers/tracks with linking and inheritance"
```

---

### Task 5: Scanner guard + demotion + reconcile wiring

**Files:**
- Modify: `src/library/librarydatabase.cpp` (`removeTracksNotInPaths`, cpp:679–706)
- Modify: `tests/test_librarydatabase.cpp`
- Modify: `src/main.cpp` (scanner wiring, ~line 508–516 region)

**Interfaces:**
- Consumes: Task 2 `reconcileJellyfinTracks`.
- Produces: `removeTracksNotInPaths` with the jellyfin guard; scan-completion triggers reconciliation.

- [ ] **Step 1: Write the failing tests** (append to `tests/test_librarydatabase.cpp`):

```cpp
private slots:
    void scannerSweepDemotesMappedRowsWhoseFileVanished(); // mapped row (path+jid, play_count 4)
                                                           // + local row, sweep with only the
                                                           // local path → mapped row: file_path NULL,
                                                           // jellyfin_id kept, play_count 4 kept
    void scannerSweepStillDeletesPureLocalRows();           // absent pure-local row is deleted;
                                                           // present rows untouched
```

- [ ] **Step 2: Run to verify failure** → FAIL.
- [ ] **Step 3: Implement** — inside `removeTracksNotInPaths`, before the existing DELETE:

```sql
UPDATE tracks SET file_path = NULL, file_hash = NULL, file_size = 0, file_mtime = 0
 WHERE jellyfin_id IS NOT NULL AND file_path IS NOT NULL
   AND file_path NOT IN (…placeholders…);
```

and add `AND jellyfin_id IS NULL` to the existing DELETE's WHERE. Return value stays the DELETE's `numRowsAffected`.

- [ ] **Step 4: Run to verify pass** → PASS.
- [ ] **Step 5: Wire reconciliation into main.cpp** — connect the scanner's `scanCompleted` (lambda) to `libraryDatabase.reconcileJellyfinTracks()`; `reconcileJellyfinTracks` already emits `libraryChanged()` when it merges, so models refresh. (Pure-local desktop behavior is untouched: with no jellyfin rows, reconcile is a no-op returning 0.)
- [ ] **Step 6: Commit**

```bash
git add src/library/librarydatabase.cpp tests/test_librarydatabase.cpp src/main.cpp
git commit -m "feat(library): scanner never deletes jellyfin rows — demote to streaming, reconcile after scans"
```

---

### Task 6: Playback resolution + playable-URL roles

**Files:**
- Modify: `src/library/librarydatabase.cpp` (`trackToMap`)
- Modify: `src/models/qtrackmodel.h/.cpp` (roles)
- Modify: `src/player/queuemanager.h/.cpp` (`playCurrent` cpp:652–669, `loadQueue` restore cpp:641–649)
- Modify: `qml/main.qml` (7 queue-feeding call sites: lines ~66, ~89, ~1108, ~1174, ~2215, ~2232, ~2244)
- Modify: `tests/test_librarydatabase.cpp`
- Create: `tests/test_queuemanager.cpp`
- Modify: `tests/CMakeLists.txt` (add `test_queuemanager`: links `Qt6::Test Qt6::Multimedia QuesterPlayer QuesterLibrary`, include dir `src`, `add_test`)

**Interfaces:**
- Consumes: Task 3 `buildStreamUrl`; Task 2 `getTrackByJellyfinId`.
- Produces: `trackToMap` gains keys `"jellyfinId"` and `"playbackUrl"`; `QTrackModel` gains roles `playbackUrl` + `jellyfinId`; `QueueManager` resolves at play time.

Resolution rule (single private helper, used by **both** `playCurrent` and the `loadQueue` restore path — both call `setSource`):

```cpp
QUrl QueueManager::resolvePlaybackUrl(const QueueItem &item) const;
// 1. trackId >= 0 → getTrack(trackId): file_path non-empty && QFile::exists → file URL
// 2. else jellyfinId non-empty → JellyfinClient::buildStreamUrl(jellyfinServer, jellyfinId)
// 3. item.url.scheme() == "jellyfin" (host == itemId) → same as 2 (getTrackByJellyfinId)
// 4. local file missing && metadata["jellyfinId"] non-empty → same as 2
// 5. otherwise: item.url unchanged (today's behavior)
```

- `trackToMap`: `"playbackUrl"` = `QUrl::fromLocalFile(filePath).toString()` when `filePath` non-empty, else `"jellyfin://" + jellyfinId`; `"jellyfinId"` passed through.
- `QTrackModel`: base query gains `jellyfin_id`; roles `playbackUrl` + `jellyfinId` computed in `data()` (playbackUrl mirrors `trackToMap`).
- `qml/main.qml` call sites: replace `Qt.resolvedUrl("file://" + model/t.filePath)` with `model/t.playbackUrl`; keep `filePath:` metadata keys as-is. For the two list-building blocks (~66, ~89) add `url: t.playbackUrl` to each item map (`playNowList`/`addToQueue(QVariantList)` read the `"url"` key).

- [ ] **Step 1: Write the failing tests**:

```cpp
// test_librarydatabase.cpp
    void trackToMapExposesPlaybackUrlAndJellyfinId(); // local row → "file://…"; streaming row →
                                                      // "jellyfin://<id>"
```

Resolver tests in `tests/test_queuemanager.cpp` (`QueueManager` needs a `MediaPlayerManager` + `LibraryDatabase`; construct in the test with a temp DB — `QTEST_GUILESS_MAIN`; CMake entry links `Qt6::Test Qt6::Multimedia QuesterPlayer QuesterLibrary`):

```cpp
    void resolverPrefersExistingLocalFile();          // mapped row, file exists → file URL
    void resolverFallsBackToStreamWhenFileMissing();  // mapped row, file deleted → stream URL
    void resolverResolvesJellyfinScheme();            // item.url == "jellyfin://abc" → stream URL
    void resolverLeavesUnknownUrlsUntouched();        // plain local url without track → unchanged
```

- [ ] **Step 2: Run to verify failure** → FAIL.
- [ ] **Step 3: Implement** per the rule block; apply the QML edits.
- [ ] **Step 4: Run to verify pass** — `ctest --test-dir build --output-on-failure` → all PASS.
- [ ] **Step 5: Commit**

```bash
git add src/ qml/main.qml tests/
git commit -m "feat(player): per-track playback resolution — local file first, Jellyfin stream fallback"
```

---

### Task 7: Visibility — disconnect hides streaming rows

**Files:**
- Modify: `src/models/qtrackmodel.cpp` (`setQuery`), `src/models/qalbummodel.cpp` (`applyFilters`), `src/models/qartistmodel.cpp` (`refresh`)
- Modify: all three models' headers if a member is needed
- Modify: `src/main.cpp` (connection wiring)

**Interfaces:**
- Consumes: Task 1 `jellyfin_only` view columns; Task 2 `jellyfinVisible`/`jellyfinVisibilityChanged`/`libraryChanged`.
- Produces: with `jellyfinVisible == false`, streaming rows vanish from Tracks/Albums/Artists views and from `searchTracks`/`getAllTracks` (Task 2 already handled the LibraryDatabase methods). Model refreshes also fire on `libraryChanged` and `jellyfinVisibilityChanged`.

- [ ] **Step 1: Write the failing tests** (append to `tests/test_librarydatabase.cpp` — models are constructible against a temp `LibraryDatabase`):

```cpp
private slots:
    void trackModelHidesStreamingRowsWhenDisconnected();  // 1 local + 1 streaming row;
                                                          // setJellyfinVisible(false) →
                                                          // QTrackModel rowCount == 1; true → 2
    void albumModelHidesJellyfinOnlyAlbums();             // jellyfin_only album visible when
                                                          // connected, hidden when not; mixed album
                                                          // (local+streaming) always visible
```

- [ ] **Step 2: Run to verify failure** → FAIL.
- [ ] **Step 3: Implement**:
  - Each model connects `jellyfinVisibilityChanged` and `libraryChanged` → its refresh path (`Qt::QueuedConnection`), alongside the existing track signals.
  - `QTrackModel::setQuery`: when `!m_database->jellyfinVisible()` append `" AND file_path IS NOT NULL"` to the WHERE clause (compose after existing filters).
  - `QAlbumModel::applyFilters`: append `" AND NOT jellyfin_only"` when hidden. `QArtistModel::refresh`: same against its `jellyfin_only` column.
- [ ] **Step 4: Run to verify pass** → PASS.
- [ ] **Step 5: Commit**

```bash
git add src/models/ tests/test_librarydatabase.cpp
git commit -m "feat(models): disconnect hides streaming rows and jellyfin-only albums/artists"
```

---

### Task 8: Wiring, Settings UI, end-to-end verification

**Files:**
- Modify: `src/main.cpp` (construction between lines 481–501; singleton + context-property registration per the established dual pattern; startup sync)
- Modify: `qml/SettingsWindow.qml` (4th tab "Jellyfin" in the TabBar at lines 96–113 + `StackLayout` child, following the ListenBrainz tab's FormLayout + `Connections` shape)
- Modify: `tests/test_jellyfinclient.cpp` (final wiring assertions are covered by earlier tasks — none new)

**Interfaces:**
- Consumes: everything above.
- Produces: user-facing feature.

- [ ] **Step 1: Wire main.cpp** — construct `JellyfinClient jellyfinClient(&libraryDatabase);` after `musicBrainzLookup` (line 481); register `qmlRegisterSingletonInstance("net.helltop.quester", 1, 0, "JellyfinClient", &jellyfinClient)` + context property `"jellyfinClient"`; connect `connectionChanged` → `libraryDatabase.setJellyfinVisible(jellyfinClient.connected())` (before engine load); after engine load, `QTimer::singleShot(500, …)` → if the client restored a session, `jellyfinClient.syncLibrary()` (mirrors the startup-scan pattern at main.cpp:584–594).
- [ ] **Step 2: Settings tab** — TabButton "Jellyfin" + `StackLayout` child: server URL `TextField` (placeholder `https://jellyfin.example.org`), username, password (`echoMode: TextInput.Password`), Connect/Disconnect buttons calling `JellyfinClient.connectToServer(…)` / `disconnectFromServer()`, "Sync now" button → `syncLibrary()`, status text bound to `connected`/`syncing` + `Connections { target: JellyfinClient; function onSyncFinished(ok, err) { … } }` for the last error. Immediate-apply (no snapshot), like the ListenBrainz section.
- [ ] **Step 3: Full build + all tests**

Run: `cmake --build build -j$(nproc) && ctest --test-dir build --output-on-failure`
Expected: all targets build; all tests PASS.

- [ ] **Step 4: Manual verification checklist** (run `./build/bin/quester`): with no Jellyfin configured, library behaves exactly as before; open Settings → Jellyfin, connect to the real server, watch Tracks/Albums/Artists fill; play a streamed track (audio + visualizer react); play a locally-present track (plays the file); disconnect → streaming rows vanish, local remain; reconnect → rows return without resync; play-count/playlist behavior unchanged for local rows.
- [ ] **Step 5: Commit + push, watch CI**

```bash
git add src/ qml/ && git commit -m "feat(jellyfin): Settings sign-in, wiring, startup sync — Jellyfin library source v1"
git push origin main
gh run watch   # linux (glibc/musl) + macos must pass; packaging steps unchanged
```

---

## Notes for the Implementer

- **Do not copy NMP's `getStreamUrl`** (`/Items/{id}/Playback/Stream` + `api_key`) — both are wrong on Jellyfin 12. Use `buildStreamUrl` exactly as specified.
- **Threading (design-doc "left to builder", decided here):** sync DB writes run on the GUI thread, batched as one transaction per fetched page (async QNAM pacing means no page runs back-to-back with another). This is a conscious v1 trade-off; if profiling shows stutters on very large libraries, the escape hatch is the scanner's background-connection pattern (`MediaLibraryScanner::createBackgroundConnection`, medialibraryscanner.h:91) — do not share the main `QSqlDatabase` across threads.
- The three reference codebases live at `~/Projects/git/nmp`, `~/Projects/git/Sung`, `~/Projects/git/finamp` for consultation; Sung's `tests/jellyfin_protocol_test.cpp` is the model for `fakeserver.h`.
- Statistics: `StatisticsManager::logPlay` is currently never called anywhere in the codebase (plays are recorded nowhere, local or streamed). That is pre-existing and out of scope here; `tracks.play_count` columns are keyed by row id, so streamed tracks will participate automatically whenever play logging gets wired.
- The visualizer taps system audio, not the player — streamed tracks light it up with zero extra work.
- MPRIS reads `currentMetadata` — streamed tracks flow through `QueueManager::playCurrent`'s `setMetadata` path unchanged.
