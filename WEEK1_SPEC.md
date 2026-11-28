# Week 1 Specification: Architecture & Database Design

> **Decisions captured from user requirements**

---

## 1. Library Locations

| Location | Priority | Implementation |
|----------|----------|----------------|
| `~/Music` (XDG_MUSIC_DIR) | Required | `QStandardPaths::MusicLocation` |
| Custom directories | Required | User-editable list in settings (KConfig) |
| Removable media | Optional | KDirWatch on mount points, auto-scan |
| Network shares (SMB/NFS) | Optional | Detect via `QStorageInfo`, warn on slow mounts |

**Settings key**: `Library/WatchDirectories` (QStringList)

---

## 2. Scan Strategy

### Initial Scan
- **Background incremental** — UI starts immediately
- Progress shown in header/status area (non-blocking)
- Priority: `~/Music` first, then custom dirs
- Resume on restart (persist scan state in DB)

### Ongoing Updates
- **KDirWatch** (KF6) for real-time file system events
- Debounce rapid events (500ms)
- Batch process: add/remove/update in single transaction
- Manual "Rescan All" action in settings

### Scan State Persistence
```sql
CREATE TABLE scan_state (
    directory TEXT PRIMARY KEY,
    last_scanned INTEGER,      -- Unix timestamp
    last_mtime INTEGER,        -- Max mtime seen
    file_count INTEGER,
    status TEXT                -- 'complete' | 'partial' | 'error'
);
```

---

## 3. Metadata Fields (Database Schema)

### Core Track Table
```sql
CREATE TABLE tracks (
    id INTEGER PRIMARY KEY,
    
    -- File identification
    file_path TEXT UNIQUE NOT NULL,      -- Absolute path
    file_hash TEXT,                      -- Blake3/xxHash for change detection
    file_size INTEGER,
    file_mtime INTEGER,                  -- Modification time
    
    -- Basic metadata (always present)
    title TEXT NOT NULL DEFAULT '',
    artist TEXT NOT NULL DEFAULT '',
    album TEXT NOT NULL DEFAULT '',
    duration INTEGER NOT NULL DEFAULT 0,  -- Milliseconds
    track_number INTEGER DEFAULT 0,
    disc_number INTEGER DEFAULT 0,
    year INTEGER DEFAULT 0,
    
    -- Extended metadata
    album_artist TEXT DEFAULT '',        -- For compilations/various artists
    composer TEXT DEFAULT '',
    genre TEXT DEFAULT '',
    bpm INTEGER DEFAULT 0,
    
    -- Embedded metadata
    lyrics TEXT DEFAULT '',              -- SYLT or USLT
    replaygain_track_gain REAL,          -- dB
    replaygain_track_peak REAL,
    replaygain_album_gain REAL,
    replaygain_album_peak REAL,
    
    -- MusicBrainz (de-collision critical)
    musicbrainz_trackid TEXT,            -- Recording MBID
    musicbrainz_artistid TEXT,           -- Artist MBID
    musicbrainz_albumid TEXT,            -- Release group MBID
    musicbrainz_albumartistid TEXT,      -- Release artist MBID
    musicbrainz_releasegroupid TEXT,
    musicbrainz_workid TEXT,             -- Work MBID (classical)
    acoustid_fingerprint TEXT,           -- AcoustID for lookup
    acoustid_id TEXT,
    
    -- Cover art
    cover_art_path TEXT,                 -- Path to extracted/freedesktop thumbnail
    cover_art_mime TEXT,                 -- image/jpeg, image/png
    cover_art_width INTEGER,
    cover_art_height INTEGER,
    has_embedded_art BOOLEAN DEFAULT 0,
    
    -- Runtime statistics
    play_count INTEGER DEFAULT 0,
    last_played INTEGER,                 -- Unix timestamp
    skip_count INTEGER DEFAULT 0,
    rating INTEGER DEFAULT 0,            -- 0-100 (0=unrated)
    
    -- Timestamps
    date_added INTEGER NOT NULL,
    date_modified INTEGER NOT NULL
);

-- Indexes for common queries
CREATE INDEX idx_tracks_artist ON tracks(artist);
CREATE INDEX idx_tracks_album ON tracks(album);
CREATE INDEX idx_tracks_artist_album ON tracks(artist, album);
CREATE INDEX idx_tracks_album_artist ON tracks(album_artist);
CREATE INDEX idx_tracks_title ON tracks(title);
CREATE INDEX idx_tracks_year ON tracks(year);
CREATE INDEX idx_tracks_genre ON tracks(genre);
CREATE INDEX idx_tracks_mb_trackid ON tracks(musicbrainz_trackid);
CREATE INDEX idx_tracks_mb_artistid ON tracks(musicbrainz_artistid);
CREATE INDEX idx_tracks_mb_albumid ON tracks(musicbrainz_albumid);
CREATE INDEX idx_tracks_added ON tracks(date_added);
CREATE INDEX idx_tracks_played ON tracks(last_played);
CREATE INDEX idx_tracks_rating ON tracks(rating);
```

### Derived/Computed Tables (Views)
```sql
-- Artists with album count, track count
CREATE VIEW artists AS
SELECT 
    artist,
    musicbrainz_artistid,
    COUNT(DISTINCT album) as album_count,
    COUNT(*) as track_count,
    MIN(year) as first_year,
    MAX(year) as last_year
FROM tracks
WHERE artist != ''
GROUP BY artist, musicbrainz_artistid;

-- Albums with artist, year, art
CREATE VIEW albums AS
SELECT 
    album,
    artist,
    album_artist,
    musicbrainz_albumid,
    musicbrainz_albumartistid,
    year,
    COUNT(*) as track_count,
    SUM(duration) as total_duration,
    MAX(cover_art_path) as cover_art_path
FROM tracks
WHERE album != ''
GROUP BY album, artist, album_artist, musicbrainz_albumid, year;

-- Genres
CREATE VIEW genres AS
SELECT genre, COUNT(*) as track_count
FROM tracks
WHERE genre != ''
GROUP BY genre;
```

---

## 4. Cover Art Strategy

### Priority Order
1. **Embedded** (ID3v2 APIC, VorbisComment METADATA_BLOCK_PICTURE, FLAC PICTURE)
2. **Local sidecar**: `folder.jpg`, `cover.jpg`, `front.jpg`, `art.jpg` in same directory
3. **freedesktop thumbnail cache**: `~/.cache/thumbnails/<size>/<hash>.png`
4. **Online fallback** (MusicBrainz Cover Art Archive, Last.fm, iTunes) — **optional, user-enabled**

### freedesktop Thumbnail Integration
```cpp
// When extracting embedded art or finding local art:
// 1. Save to ~/.cache/thumbnails/normal/<file_hash>.png (128x128)
// 2. Save to ~/.cache/thumbnails/large/<file_hash>.png (256x256)
// 3. Record path in DB as cover_art_path
// 4. Follow freedesktop thumbnail spec (mtime-based invalidation)
```

### Thumbnail Spec Compliance
- Use `QStandardPaths::CacheLocation` + `/thumbnails`
- Hash: `QString(QCryptographicHash::hash(filePath.toUtf8(), QCryptographicHash::Md5).toHex())`
- PNG format, max 256px largest dimension
- Store original mtime in `::x-directory-mtime` extended attribute or companion `.png.mtime` file

---

## 5. Playlist Formats

### Primary: Custom JSON (Quester Playlist Format)
```json
{
  "version": 1,
  "name": "My Playlist",
  "description": "Created 2026-01-15",
  "created": 1705320000,
  "modified": 1705320000,
  "tracks": [
    {
      "file_path": "/home/user/Music/Artist/Album/01 Track.flac",
      "title": "Track",
      "artist": "Artist",
      "album": "Album",
      "duration": 240000,
      "musicbrainz_trackid": "abcd-1234-...",
      "position": 0
    }
  ]
}
```

### Import Converters (Utility)
| Format | Import | Export |
|--------|--------|--------|
| M3U/M3U8 | ✅ | ✅ |
| PLS | ✅ | ✅ |
| XSPF | ✅ | ✅ |
| JSON (native) | ✅ | ✅ |

**Converter location**: `src/playlists/playlistconverter.{h,cpp}`

---

## 6. Technical Stack Decisions

| Component | Choice | Rationale |
|-----------|--------|-----------|
| **Metadata** | TagLib primary + QMediaMetaData fallback | Full format support, graceful degradation |
| **Database** | QtSql + SQLite (WAL mode) | Zero config, ACID, concurrent reads |
| **MusicBrainz** | Embedded MBID preferred, API fallback | Offline-first, de-collision critical |
| **File Watch** | KDirWatch (KF6) | Handles inotify limits, KDE-native |
| **Scanner Thread** | QThread + QtConcurrent | In-process, shared memory, cancellable |

---

## 7. Class Architecture (Week 2-3 Implementation)

### Core Classes
```cpp
// src/library/
├── librarydatabase.h/cpp       // SQLite wrapper, migrations, queries
├── trackmetadata.h/cpp         // TagLib/QMediaMetaData extraction
├── medialibraryscanner.h/cpp   // Directory scan, KDirWatch integration
├── coverartprovider.h/cpp      // Embedded + local + freedesktop + online
└── musicbrainzlookup.h/cpp     // MBID lookup via MusicBrainz API

// src/player/
├── mediaplayermanager.h/cpp    // QMediaPlayer + QAudioOutput wrapper
├── queuemanager.h/cpp          // Playback queue, shuffle, repeat
├── playlistmanager.h/cpp       // Persistent playlists (JSON + import/export)
└── audiooutputselector.h/cpp   // Device selection (PipeWire/Pulse/ALSA)
```

### QML Models (Week 3-4)
```cpp
// src/models/
├── trackmodel.h/cpp            // SqlQueryModel for tracks
├── albummodel.h/cpp            // SqlQueryModel for albums
├── artistmodel.h/cpp           // SqlQueryModel for artists
├── queuemodel.h/cpp            // ListModel for playback queue
├── playlistmodel.h/cpp         // SqlQueryModel for playlists
└── filesystemmodel.h/cpp       // Directory browser
```

---

## 8. CMake Additions (Week 1)

```cmake
# TagLib
find_package(TagLib REQUIRED)

# KDE Frameworks
find_package(KF6 REQUIRED COMPONENTS
    Config
    ConfigWidgets
    CoreAddons
    DBusAddons
    GlobalAccel
    I18n
    Notifications
    StatusNotifierItem
    WidgetsAddons
    KIO            # For KDirWatch, file dialogs
)

# Qt Multimedia
find_package(Qt6 REQUIRED COMPONENTS Multimedia Sql)

# Network (MusicBrainz API)
find_package(Qt6 REQUIRED COMPONENTS Network)

# Cryptographic hash (file hashing, thumbnail names)
find_package(Qt6 REQUIRED COMPONENTS Core)

# Targets
add_library(QuesterLibrary STATIC
    src/library/librarydatabase.cpp
    src/library/trackmetadata.cpp
    src/library/medialibraryscanner.cpp
    src/library/coverartprovider.cpp
    src/library/musicbrainzlookup.cpp
)

add_library(QuesterPlayer STATIC
    src/player/mediaplayermanager.cpp
    src/player/queuemanager.cpp
    src/player/playlistmanager.cpp
    src/player/audiooutputselector.cpp
)

add_library(QuesterModels STATIC
    src/models/trackmodel.cpp
    src/models/albummodel.cpp
    src/models/artistmodel.cpp
    src/models/queuemodel.cpp
    src/models/playlistmodel.cpp
    src/models/filesystemmodel.cpp
)

# Link dependencies
target_link_libraries(QuesterLibrary PRIVATE
    Qt6::Core Qt6::Sql Qt6::Network
    TagLib::TagLib
    KF6::CoreAddons KF6::KIO
)

target_link_libraries(QuesterPlayer PRIVATE
    Qt6::Core Qt6::Multimedia
    QuesterLibrary
)

target_link_libraries(QuesterModels PRIVATE
    Qt6::Core Qt6::Qml Qt6::Sql
    QuesterLibrary
)
```

---

## 9. Settings Schema (KConfig)

```ini
[Library]
WatchDirectories=$HOME/Music,/mnt/media/music
ScanOnStartup=true
WatchForChanges=true
ExtractEmbeddedArt=true
FetchOnlineArt=false
MusicBrainzLookup=true

[Playback]
DefaultVolume=80
CrossfadeDuration=0
ReplayGainMode=track  # off, track, album
OutputDevice=default

[Appearance]
VisualizerEnabled=true
VisualizerStyle=bars
Theme=system

[Integration]
MPRISEnabled=true
SystemTrayEnabled=true
GlobalShortcutsEnabled=true
NotificationsEnabled=true
```

---

## 10. Week 1 Deliverables Checklist

- [ ] **Database schema** finalized (SQL migration files)
- [ ] **CMakeLists.txt** updated with new dependencies
- [ ] **LibraryDatabase** class skeleton with migration framework
- [ ] **TrackMetadata** extractor interface (TagLib + QMediaMetaData)
- [ ] **Settings** keys defined in KConfig
- [ ] **MusicBrainz API** client skeleton
- [ ] **CoverArtProvider** interface design
- [ ] **Playlist JSON** schema documented
- [ ] **Converter utilities** spec for M3U/PLS/XSPF → JSON

---

## 11. Open Questions for Week 2

1. **ReplayGain scanner** — compute during initial scan or on-demand?
2. **AcoustID fingerprinting** — integrate for MusicBrainz lookup?
3. **Cue sheet support** — parse `.cue` files for single-file albums?
4. **Multiple library databases** — per-user vs system-wide?
5. **Backup/restore** — export/import library metadata?

---

*Ready to proceed to Week 2 implementation?*