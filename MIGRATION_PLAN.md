# Quester Migration Plan: MPD → Qt Multimedia

## Overview
Replace the MPD backend with Qt Multimedia (QMediaPlayer) while modernizing the UI. This is a **complete architectural rewrite** of the backend with significant frontend updates.

---

## Phase 1: Architecture Design (Week 1)

### 1.1 New Backend Architecture
```
┌─────────────────────────────────────────────────────────────┐
│                    Qt Multimedia Backend                      │
├─────────────────────────────────────────────────────────────┤
│  MediaPlayerManager (QObject)                                 │
│  ├── QMediaPlayer - Core playback                             │
│  ├── QAudioOutput - Audio routing                             │
│  ├── MediaLibraryScanner - Local file indexing                │
│  ├── PlaylistManager - Queue/playlist handling                │
│  ├── MetadataExtractor - Tag reading (TagLib/Qt)              │
│  └── CoverArtProvider - Album art fetching                    │
└─────────────────────────────────────────────────────────────┘
```

### 1.2 Key Design Decisions
| Aspect | Decision |
|--------|----------|
| **File Discovery** | `QFileSystemWatcher` + recursive scan on startup |
| **Metadata** | TagLib (via `taglib` C++ lib) or `QMediaMetaData` |
| **Library Persistence** | SQLite (QtSql) for fast queries |
| **Playback** | `QMediaPlayer` + `QAudioOutput` |
| **Playlist Format** | M3U/PLS + custom JSON for extended metadata |
| **Cover Art** | Embedded tags + `freedesktop.org` thumbnail spec + online fallback |

---

## Phase 2: Core Backend Implementation (Weeks 2-3)

### 2.1 MediaPlayerManager
```cpp
// src/mediaplayer/mediaplayermanager.h
class MediaPlayerManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(PlaybackState state READ state NOTIFY stateChanged)
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)
    Q_PROPERTY(qint64 duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(qreal volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(LoopMode loopMode READ loopMode WRITE setLoopMode NOTIFY loopModeChanged)
    Q_PROPERTY(bool shuffle READ shuffle WRITE setShuffle NOTIFY shuffleChanged)

public:
    enum class PlaybackState { Stopped, Playing, Paused };
    enum class LoopMode { Off, Queue, Track };
    Q_ENUM(PlaybackState)
    Q_ENUM(LoopMode)

    // Playback control
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void seek(qint64 position);
    Q_INVOKABLE void setVolume(qreal volume);
    Q_INVOKABLE void setMuted(bool muted);
    Q_INVOKABLE void setLoopMode(LoopMode mode);
    Q_INVOKABLE void setShuffle(bool enabled);

    // Queue management
    Q_INVOKABLE void addToQueue(const QUrl &url);
    Q_INVOKABLE void addToQueue(const QStringList &urls);
    Q_INVOKABLE void removeFromQueue(int index);
    Q_INVOKABLE void clearQueue();
    Q_INVOKABLE void playQueueIndex(int index);

signals:
    void stateChanged();
    void positionChanged();
    void durationChanged();
    void volumeChanged();
    void mutedChanged();
    void loopModeChanged();
    void shuffleChanged();
    void currentMediaChanged(const QUrl &url, const QVariantMap &metadata);
    void queueChanged();
    void errorOccurred(QString error);
};
```

### 2.2 MediaLibraryScanner
```cpp
// src/library/medialibraryscanner.h
class MediaLibraryScanner : public QObject {
    Q_OBJECT
public:
    struct Track {
        QString title;
        QString artist;
        QString album;
        QString albumArtist;
        QString genre;
        int year = 0;
        int trackNumber = 0;
        int discNumber = 0;
        qint64 duration = 0;
        QUrl fileUrl;
        QString artPath;  // Embedded or sidecar
        QString mbid;     // MusicBrainz ID if available
    };

    Q_INVOKABLE void scanDirectory(const QUrl &directory);
    Q_INVOKABLE void rescanAll();
    Q_INVOKABLE QVariantList getAllTracks() const;
    Q_INVOKABLE QVariantList getArtists() const;
    Q_INVOKABLE QVariantList getAlbums(const QString &artist = "") const;
    Q_INVOKABLE QVariantList search(const QString &query) const;

signals:
    void scanProgress(int current, int total, const QString &currentFile);
    void scanCompleted(const QVariantList &tracks);
    void trackAdded(const QVariantMap &track);
    void trackRemoved(const QUrl &url);
    void trackUpdated(const QVariantMap &track);
};
```

### 2.3 Database Schema (SQLite)
```sql
-- Library database
CREATE TABLE tracks (
    id INTEGER PRIMARY KEY,
    file_path TEXT UNIQUE NOT NULL,
    title TEXT,
    artist TEXT,
    album TEXT,
    album_artist TEXT,
    genre TEXT,
    year INTEGER,
    track_number INTEGER,
    disc_number INTEGER,
    duration INTEGER,  -- milliseconds
    art_path TEXT,
    mbid TEXT,
    date_added INTEGER,
    last_modified INTEGER,
    play_count INTEGER DEFAULT 0,
    last_played INTEGER,
    rating INTEGER DEFAULT 0
);

CREATE INDEX idx_tracks_artist ON tracks(artist);
CREATE INDEX idx_tracks_album ON tracks(album);
CREATE INDEX idx_tracks_artist_album ON tracks(artist, album);
CREATE INDEX idx_tracks_title ON tracks(title);

CREATE TABLE playlists (
    id INTEGER PRIMARY KEY,
    name TEXT UNIQUE NOT NULL,
    created INTEGER,
    modified INTEGER
);

CREATE TABLE playlist_tracks (
    playlist_id INTEGER,
    track_id INTEGER,
    position INTEGER,
    PRIMARY KEY (playlist_id, track_id),
    FOREIGN KEY (playlist_id) REFERENCES playlists(id),
    FOREIGN KEY (track_id) REFERENCES tracks(id)
);
```

---

## Phase 3: QML Model Layer (Week 3-4)

### 3.1 Replace MPD Models with Qt Models
| Old Model | New Model | Notes |
|-----------|-----------|-------|
| `AlbumModel` | `AlbumModel` | Same interface, SQL-backed |
| `TrackModel` | `TrackModel` | SQL-backed |
| `BrowserModel` | `FileSystemModel` | `QFileSystemModel` or custom |
| `QueueModel` | `QueueModel` | In-memory, synced to DB |
| `PlaylistModel` | `PlaylistModel` | SQL-backed |
| `PlaylistTrackModel` | `PlaylistTrackModel` | SQL-backed |

### 3.2 Unified Library Model (New)
```qml
// qml/LibraryModel.qml
import QtQml.Models

Item {
    property var allTracksModel: SqlQueryModel { ... }
    property var artistsModel: SqlQueryModel { ... }
    property var albumsModel: SqlQueryModel { ... }
    property var genresModel: SqlQueryModel { ... }
    property var yearsModel: SqlQueryModel { ... }
    
    // Grouped views for different UI modes
    function getAlbumsByArtist(artist) { ... }
    function getTracksByAlbum(album, artist) { ... }
    function search(query) { ... }
}
```

---

## Phase 4: UI Modernization (Weeks 4-6)

### 4.1 Visualizer → Qt Quick 3D / Canvas2D
- Replace current `Canvas` visualizer with **Qt Canvas2D** (Qt 6.12+) for GPU-accelerated 2D
- Or use **Qt Quick 3D** for 3D visualizations
- See `qt-canvas2d` skill for best practices

### 4.2 Kirigami → Modern Qt Quick Controls
- Update to Qt 6.8+ APIs
- Use `QtQuick.Controls.Material` or `QtQuick.Controls.Fusion` for theming
- Follow KDE HIG for spacing, typography, motion

### 4.3 New UI Components Needed
| Component | Purpose |
|-----------|---------|
| `MediaLibraryView` | Unified library browser (artists/albums/tracks/genres) |
| `QueueView` | Playback queue with drag-reorder |
| `PlaylistEditor` | Create/edit/save playlists |
| `NowPlayingView` | Full-screen now playing with visualizer |
| `MiniPlayer` | Compact playback controls |
| `SettingsDialog` | Use `KConfigDialog` or native Kirigami.FormLayout |

---

## Phase 5: KDE Integration (Week 6-7)

### 5.1 Desktop Entry & AppStream
```ini
# resources/quester.desktop
[Desktop Entry]
Name=Quester
GenericName=Music Player
Comment=Play and organize your music collection
Exec=quester %F
Icon=quester
Terminal=false
Type=Application
Categories=AudioVideo;Audio;Player;Qt;KDE;
MimeType=audio/mpeg;audio/ogg;audio/flac;audio/x-wav;audio/mp4;x-content/audio-player;
StartupNotify=true
StartupWMClass=quester
DBusActivatable=true
Actions=PlayPause;Next;Previous;Stop;

[Desktop Action PlayPause]
Name=Play/Pause
Exec=quester --play-pause
Icon=media-playback-pause

[Desktop Action Next]
Name=Next Track
Exec=quester --next
Icon=media-skip-forward

[Desktop Action Previous]
Name=Previous Track
Exec=quester --previous
Icon=media-skip-backward

[Desktop Action Stop]
Name=Stop
Exec=quester --stop
Icon=media-playback-stop
```

```xml
<!-- resources/org.kde.quester.appdata.xml -->
<?xml version="1.0" encoding="UTF-8"?>
<component type="desktop-application">
  <id>org.kde.quester</id>
  <name>Quester</name>
  <summary>Modern Music Player</summary>
  <description>
    <p>Quester is a modern, beautiful music player for your local collection.</p>
    <p>Features:</p>
    <ul>
      <li>Fast library scanning with SQLite backend</li>
      <li>Beautiful visualizations</li>
      <li>MPRIS 2 support for desktop integration</li>
      <li>Global media keys</li>
      <li>KDE Plasma integration</li>
    </ul>
  </description>
  <url type="homepage">https://github.com/yourusername/quester</url>
  <url type="bugtracker">https://github.com/yourusername/quester/issues</url>
  <metadata_license>CC0-1.0</metadata_license>
  <project_license>GPL-3.0-or-later</project_license>
  <provides>
    <binary>quester</binary>
  </provides>
  <screenshots>
    <screenshot type="default">
      <image>https://raw.githubusercontent.com/.../screenshot.png</image>
    </screenshot>
  </screenshots>
  <releases>
    <release version="1.0.0" date="2026-01-15"/>
  </releases>
</component>
```

### 5.2 MPRIS 2 Support (Keep Existing)
- The current D-Bus implementation is excellent - **keep it**
- Just connect it to the new `MediaPlayerManager` instead of `MpdClient`

### 5.3 System Tray → KStatusNotifierItem
```cpp
// Use KStatusNotifierItem from KF6::StatusNotifierItem
#include <KStatusNotifierItem>
// Better Plasma integration than QSystemTrayIcon
```

### 5.4 Global Shortcuts → KGlobalAccel
```cpp
#include <KGlobalAccel>
// Register media keys: Play/Pause, Next, Previous, Stop, Volume
```

### 5.5 Notifications → KNotification
```cpp
#include <KNotification>
// Native Plasma notifications with actions
```

---

## Phase 6: Settings & Persistence (Week 7)

### 6.1 KConfig Migration
```cpp
// Replace QSettings with KConfig
#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>

// Settings categories:
// - Playback (volume, loop, shuffle, crossfade, replaygain)
// - Library (watch folders, scan on startup, file types)
// - Appearance (theme, visualizer, now playing view)
// - Integration (MPRIS, system tray, notifications, global shortcuts)
// - Advanced (audio output device, buffer size, sample rate)
```

### 6.2 Settings Dialog
- Use `Kirigami.FormLayout` with `KConfigDialogManager` for automatic sync

---

## Phase 7: Testing & Polish (Week 8)

### 7.1 Test Coverage
- Unit tests for `MediaPlayerManager`, `MediaLibraryScanner`
- Integration tests for database operations
- UI tests with `Qt Quick Test`

### 7.2 Performance
- Profile library scanning with large collections (10k+ tracks)
- Optimize SQL queries with proper indexes
- Test visualizer performance at 60fps

---

## CMake Changes Required

### New Dependencies
```cmake
# Qt Multimedia
find_package(Qt6 REQUIRED COMPONENTS Multimedia)

# TagLib for metadata (optional - can use QMediaMetaData)
find_package(TagLib REQUIRED)

# KDE Frameworks 6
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
)
```

### New Targets
```cmake
# Library scanner as separate library for testing
add_library(QuesterLibrary STATIC
    src/library/medialibraryscanner.cpp
    src/library/trackmetadata.cpp
    src/library/librarydatabase.cpp
)

# Main player
add_library(QuesterPlayer STATIC
    src/player/mediaplayermanager.cpp
    src/player/queuemanager.cpp
    src/player/playlistmanager.cpp
)
```

---

## Migration Checklist

### Backend
- [ ] `MediaPlayerManager` - QMediaPlayer wrapper
- [ ] `MediaLibraryScanner` - File discovery + TagLib metadata
- [ ] `LibraryDatabase` - SQLite schema + queries
- [ ] `QueueManager` - Playback queue with shuffle/repeat
- [ ] `PlaylistManager` - Persistent playlists
- [ ] `CoverArtProvider` - Embedded + online fallback

### Models (QML-facing)
- [ ] `AlbumModel` - SQL-backed
- [ ] `TrackModel` - SQL-backed
- [ ] `ArtistModel` - SQL-backed
- [ ] `QueueModel` - In-memory list
- [ ] `PlaylistModel` - SQL-backed
- [ ] `FileSystemModel` - Directory browser

### UI
- [ ] Main window restructuring
- [ ] Library view (artists/albums/tracks/genres/years)
- [ ] Queue view with drag-reorder
- [ ] Playlist editor
- [ ] Now playing view with visualizer
- [ ] Mini player / compact mode
- [ ] Settings dialog (KConfig)

### KDE Integration
- [ ] Desktop file with actions
- [ ] AppStream metadata
- [ ] MPRIS 2 (adapt existing)
- [ ] KStatusNotifierItem (system tray)
- [ ] KGlobalAccel (media keys)
- [ ] KNotification (track change notifications)
- [ ] KConfig (settings)

### Build System
- [ ] Update CMakeLists.txt
- [ ] Add new dependencies
- [ ] Configure install rules for desktop/appstream files

---

## Estimated Timeline: 8 Weeks

| Phase | Duration | Deliverable |
|-------|----------|-------------|
| 1. Architecture | 1 week | Design docs, schema |
| 2. Core Backend | 2 weeks | Working playback + library |
| 3. QML Models | 1-2 weeks | Models exposing new backend |
| 4. UI Modernization | 2-3 weeks | Modern Kirigami UI |
| 5. KDE Integration | 1-2 weeks | Full Plasma integration |
| 6. Settings | 1 week | KConfig-based settings |
| 7. Testing | 1 week | Test suite, polish |

---

## Risk Mitigation

| Risk | Mitigation |
|------|------------|
| TagLib dependency | Start with `QMediaMetaData`, add TagLib only if needed |
| Large library performance | Use SQLite with WAL mode, background scanning |
| Visualizer performance | Use Qt Canvas2D (GPU), fallback to CPU Canvas |
| MPRIS compatibility | Keep existing D-Bus code, just swap backend |
| Breaking changes | Develop new backend in parallel, feature-flag switch |

---

## Next Steps

1. **Approve this plan** or request modifications
2. **Create feature branch** for migration
3. **Set up new CMake structure** with Qt Multimedia
4. **Implement Phase 1-2** (backend first, then models)
5. **Iterate on UI** with new models