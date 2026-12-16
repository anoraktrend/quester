# Unified header/drawer chrome, deterministic icons, system light/dark — design

Date: 2026-12-15
Status: proposed
Branch: `unified-header-chrome` (stacked on `unified-player-footer` @ `74df9c0`)

## Intent

One header and one drawer on every platform, taking the Android/PureDarwin
themed chrome as the standard; icons that contrast on every surface and every
render backend; and the app following the system light/dark mode instead of
being permanently dark off-Android.

## Evidence gathered (why the current chrome misbehaves)

1. **Three icon sources.** Off-Android `MIcon` renders `QIcon::fromTheme`
   artwork from whatever theme the machine has: Oxygen on the dev box
   (glossy, visible), Breeze on PureDarwin (dark grey → invisible on dark
   surfaces), hicolor/none elsewhere. Android alone uses the bundled Material
   Symbols font. `src/main.cpp:473` pins `QIcon::setThemeName("breeze")` only
   under `#ifdef Q_OS_ANDROID`; desktop rides the ambient theme.
2. **`Kirigami.Icon.color` only paints through the mask shader.** Kirigami
   6.33 `src/primitives/icon.cpp`: the RHI path selects `icon_mask_*` when
   `isMask` is true and feeds it `mask_color = color`; the software path
   (`SoftwareRectangleNode`) gets only `setImage()` — no tint at all; and
   `PlatformTheme::iconFromTheme()` is `Q_UNUSED(customColor)`, so colorization
   never happens in C++ without a KDE platform theme. Kirigami's own chrome
   that renders correctly (`GlobalDrawerActionItem.qml:104`,
   `BreadcrumbControl.qml:191`) sets `isMask: true`.
3. **`isMask` alone is not safe with ambient themes.** RHI before/after shots
   (Xvfb + llvmpipe, `/tmp/opencode/cmp_rhi_before_after.png`) show the tint
   working, but the mask fills the artwork's *alpha silhouette*: Oxygen's
   duotone media buttons become solid white discs. The fix must control the
   artwork, not just the mask flag.
4. **Symbolic coverage.** The committed `android/breeze-icons-6.32.0.tar.xz`
   ships 2862 symbolic action icons; all 20 names Quester uses have a
   `-symbolic` variant except `playlist-editor`, whose replacement
   `view-media-playlist-symbolic` exists. Symbolic artwork is a pure glyph
   silhouette, i.e. exactly what the mask shader needs.
5. **No light/dark source off-Android.** `src/theming/systemtheme_stub.cpp`
   keeps `SystemTheme.available == false`, so QML falls back to
   `Kirigami.Theme` (and to hardcoded `noPlatformTheme` colors on PD) and the
   app is dark everywhere, always. The freedesktop portal
   (`org.freedesktop.portal.Settings`, `org.freedesktop.appearance`
   `color-scheme`) answers on this host, so Linux has a live signal; macOS/PD
   has `AppleInterfaceStyle`.

## Goals

- Same header on all platforms: ☰ + app name + icon-only view/filter/playlist
  controls, all `MIcon`, all tinted from the theme colors.
- Same drawer on all platforms: the themed `GlobalDrawer` list; Kirigami's
  desktop *menu mode* (native menu bar) retired.
- Icons resolve to bundled artwork on every platform, tint correctly on RHI
  and never depend on the ambient icon theme.
- System light/dark mode switches the whole app live on Linux and PD/macOS.

## Non-goals

- Restyling Kirigami-internal dialogs/pages (settings body, about page): they
  keep ambient-theme icons where they show any.
- Keyboard accelerators for the retired menu bar (actions stay reachable from
  the drawer and header; noted as an accepted loss).
- Subsetting the Material Symbols font (Android-only concern, follow-up).
- Windows light/dark backend (registry watch) — designed as optional, not
  built now.
- The Android look of the glyphs: Android keeps the font path unchanged.

## Design

### 1a. Why the header tints and nothing else does (measured after the first draft)

Setting `QT_QUICK_CONTROLS_MATERIAL_FOREGROUND` white → green recolored the
entire header band (drawer handle, title, unchecked action icons) and *nothing
else*: diff bbox `y 21..43`, 1162 green icon pixels in the header, 0 in the
footer, footer bytes identical (`/tmp/opencode/cmp_green.png`). The checked
action stayed accent-pink in both runs.

Header icons are QQC2 `ToolButton`s rendered by the style:
`QtQuick/Controls/Material/ToolButton.qml:25-32` feeds
`checked || highlighted ? Material.accent : Material.foreground` into
`IconLabel`, which colorizes the icon pixmap **on the CPU** — independent of
render backend and of any platform theme. `qml/main.qml:45` binds
`Material.foreground: themeTextColor`, which is why the PureDarwin header looks
correct even with no platform theme installed.

`MIcon` opts out of that path by installing its own `Kirigami.Icon` as
`contentItem`, so its only remaining tint routes are the platform theme
(`PlatformTheme::iconFromTheme` is `Q_UNUSED(customColor)` unless
frameworkintegration overrides it — that is what makes Breeze look right on
Plasma) and the RHI mask shader (`isMask`). PureDarwin has neither → raw dark
Breeze artwork. The one dim glyph inside the otherwise-correct header — the
`Kirigami.SearchField` search icon, a `Primitives.Icon` — is the same exception
inside a single bar.

### 1b. Bundled symbolic icon theme, tinted through the style (icon strategy B)

- New script `scripts/extract-symbolic-icons.sh` extracts the 21 needed
  `-symbolic.svg` files from the committed breeze tarball into
  `resources/icons/quester-symbolic/actions/` plus an `index.theme`
  (Name=quester-symbolic, Directories=actions/22, no inherits). The SVGs are
  committed; the script is the provenance record and is rerunnable.
- `resources/resources.qrc` gains `<qresource prefix="/icons">` entries so the
  theme lives at `:/icons/quester-symbolic/`. Qt's icon loader already sees
  `:/icons` as a search path on Apple platforms (`src/main.cpp:478-500`
  comment) and the extended standard locations cover the rest; `:/icons` is
  added to `themeSearchPaths()` explicitly for symmetry.
- `src/main.cpp`: off-Android, `QIcon::setFallbackThemeName("quester-symbolic")`.
  Fallback (not primary) so KDE sessions still prefer the system Breeze
  artwork for Kirigami-internal names, while every name we request with
  `-symbolic` resolves deterministically (system Breeze has the same symbolic
  files; off-KDE the bundle answers).
- Buttons stop overriding `contentItem` with `MIcon` and hand the icon to the
  style instead: `ToolButton { icon.name: breezeName + "-symbolic"; icon.color:
  <theme color> }`. The CPU colorization that already makes the header correct
  then also fixes the footer, the drawer entries and the album-detail buttons —
  on software *and* RHI, on PD and Windows, with or without a platform theme.
  Android keeps `MIcon`'s font glyph (no icon theme there).
- `MIcon` keeps a standalone mode for icons that are not inside a control:
  `Kirigami.Icon { source: breezeName + "-symbolic"; isMask: true; color }`.
  Those still tint only through the RHI mask shader; the software caveat is
  confined to them and documented in code.
- `breezeName: "playlist-editor"` becomes `"view-media-playlist"` at its use
  site (the former has no `-symbolic` variant).

### 2. Header unification

- `androidHeaderComponent` (`qml/main.qml:673`) is renamed `appHeaderComponent`
  and its Loader (`:912`) becomes active on all platforms;
  `pageStack.globalToolBar.style` becomes
  `Kirigami.ApplicationHeaderStyle.None` everywhere (`:53`, `:911`).
- `page.desktopActions` (`:922-955`) is deleted: its five controls are exactly
  the five the header already hosts as MIcons (view modes, filter, playlists).
- Filter field: inline `Kirigami.SearchField` in the header when
  `window.width >= 500`, else the existing Android popup button. The inline
  field reuses the current `displayComponent` body (debounced
  `coverFlow.libraryFilter` binding).
- `SafeArea.margins.top` stays as-is (0 off-mobile); the header's
  `implicitHeight: 56 + safeTop` already degenerates correctly on desktop.
- Page top padding (`:898`) loses its Android special case once the header is
  global: `topPadding: padding + SafeArea.margins.top` everywhere would
  double-count on Android, so it becomes `topPadding: padding` plus the
  header height handled by the Loader as today — verified by shots on both
  form factors.

### 3. Drawer unification

- `Kirigami.GlobalDrawer.isMenu` (`:781`) becomes `false` on all platforms and
  `handleVisible` (`:785`) `true`; the ☰ in the unified header opens it
  everywhere. Desktop loses the native menu bar (Library/Wrapped/Settings);
  the drawer already lists those entries with glyphs and themed colors.
- Drawer entries keep `MIcon` glyphs; with section 1 they tint in both modes.

### 4. System light/dark pickup

- `SystemTheme` gains a desktop presence without stealing Android's role:
  new property `bool colorSchemeDark` (notify `schemeChanged`) implemented per
  platform in `src/theming/`:
  - Linux (`systemtheme_linux.cpp`, new): QDBus call
    `org.freedesktop.portal.Settings.Read("org.freedesktop.appearance",
    "color-scheme")` at startup plus a `SettingChanged` signal match; value
    1 → dark, 2 → light, 0 → keep current. No portal → stay dark (today's
    behavior).
  - PD/macOS (`systemtheme_apple.cpp`, new): the desktop's appearance is a set
    of **global-domain preferences**, not an API — PD has no
    `xdg-desktop-portal` (grep over the tree: no `org.freedesktop.portal`
    reference at all) and the theme lives in AppKit, which a Qt/Wayland client
    does not link. Read them with CoreFoundation only. See "PD data source"
    below for the keys, values and the live-change signal, all measured on the
    guest on 2026-12-16.
  - `systemtheme_stub.cpp` shrinks to the Windows/other case (dark).
- QML wiring (`qml/main.qml`): when `SystemTheme.available` is false (i.e. not
  Android), `Kirigami.Theme.colorScheme` and the Material theme follow
  `SystemTheme.colorSchemeDark`; the `noPlatformTheme` fallback palette
  (`:29-47`) gains light variants (`#fafafa`/`#ffffff`/`#eeeeee`-class) chosen
  by the same flag, and `themeTextColor` follows. Because every icon tint and
  surface color already flows from those properties, light mode needs no
  per-item changes.
- Android unchanged: `SystemTheme.available` true keeps wallpaper palette +
  system night mode as today.

### 4a. PD data source (measured on the guest, 2026-12-16)

Probes: `/tmp/opencode/pdtheme-probe.c` (CoreFoundation only, no AppKit, no
Objective-C), `/tmp/opencode/pdpref-cache-test.c`, `/tmp/opencode/notifytest.c`,
`/tmp/opencode/distpost.m`. All compiled and run by the guest's own clang.

**Mode — a global preference, not an API.** Settings > Appearance writes the
global domain (`src/Userspace/Settings/SettingsView.m:934-935`):
`AppleInterfaceStyle = "Dark"`, or the key removed for light, plus
`AppleInterfaceStyleSwitchesAutomatically = YES` for auto. AppKit's
`systemAppearanceName()` (`src/Frameworks/AppKit/NSAppearance.m`) resolves it as:
auto wins, and then dark iff `tm_hour >= 19 || tm_hour < 7`; otherwise dark iff
the string equals `Dark` (case-insensitive). Absent = **light**. The same read is
what `pddecor` (`src/Userspace/pddecor/main.m:79`), the MenuBar apps and
loginwindow use, so it is the system-wide truth — including for the compositor
drawn window frame, which per the handbook "follows only Light or Dark" for
non-AppKit clients. Guest state at probe time: `AppleInterfaceStyle` unset
(light), `AppleAccentColor = 5`.

Read it as `CFPreferencesCopyAppValue(CFSTR("AppleInterfaceStyle"),
kCFPreferencesAnyApplication)` after `CFPreferencesAppSynchronize` (see cache
rule below). No AppKit linkage, no objc runtime, no Apple SDK.

**Accent — an integer index.** `+[NSColor controlAccentColor]`
(`src/Frameworks/AppKit/NSColor.subproj/NSColor.m:232-262`) maps the global
`AppleAccentColor` to: `-1 #8c8c8c, 0 #e5483f, 1 #f08a24, 2 #f2c230, 3 #4cae4f,
4 #007aff (unset default), 5 #9b4fd1, 6 #e0457b`. The guest is at 5 → purple.
A theme may replace AppKit's `accent` colour with the global string default
`PDThemeAccentColor` (`NSInterfacePart/NSInterfaceTheme.m:1004-1005`); unset here.

**Surfaces — theme file, then built-in tables.** `+[NSColor
_systemColorNamed:dark:]` (`NSColor.m:721`) tries the theme first
(`PDThemeSystemColor` → `-[NSInterfaceTheme fileColorNamed:dark:]`), then
`_pdSystemDarkColors` when dark, then `_pdSystemColors` (`NSColor.m:603`). The
theme search order is `~/Library/Themes/Default.theme/Info.plist` →
`/Library/Themes/Default.theme/Info.plist` → `/System/Library/Themes/Default.plist`,
`colors` entries being `"r g b [a]"` strings (0..1) or `{light, dark}` dicts.
Measured on the guest: only the `/System` file exists, it has 5 legacy keys and
**no `colors` dict** — so today the built-in tables are what the desktop draws
with. Mirror them (and read the plist so a real theme is honoured later):

| name | light | dark |
| --- | --- | --- |
| `windowBackgroundColor` | 0.93 grey | 0.20 grey |
| `controlBackgroundColor` / `textBackgroundColor` | 1.00 | 0.12 |
| `controlAlternatingRowColor` | 0.96 | 0.16 |
| `controlTextColor` / `textColor` | black | white |
| `labelColor` / `secondaryLabelColor` | black α.85 / α.50 | white α.85 / α.55 |
| `separatorColor` | black α.10 | white α.10 |
| `gridColor` | 0.87 | 0.30 |
| `headerColor` | 0.85 | 0.20 |
| `underPageBackgroundColor` | 0.59 | 0.16 |
| `selectedContentBackgroundColor` | #0063e0 | — |
| `linkColor` | #0069d9 | #409cff |

**Live change — notify(3), and two traps.** Settings posts
`AppleInterfaceThemeChangedNotification` on `NSDistributedNotificationCenter`
(`SettingsView.m:937`). PD's Foundation implements that as a notify(3) name
**`org.puredarwin.distributed_notification`** plus a record log
`/var/run/puredarwin-distnote.log` (magic `PNOT`, capped at 1 MiB;
`NSDistributedNotificationCenter.m:44,52-68,260`), and `notifyd` runs (pid 4).
Verified end to end: a second process registered on that name woke on the fd the
moment a Foundation poster fired the notification (log 417 → 628 bytes).

1. CF's *own* distributed center uses a different wire name,
   `org.puredarwin.distnote.<name>`
   (`CFNotificationCenter_PureDarwin.c:116`, `:26` of the post path), so a
   `CFNotificationCenterGetDistributedCenter` observer never hears a Foundation
   post. Register on the Foundation name.
2. CF's observer registers with `notify_register_dispatch(...,
   dispatch_get_main_queue(), ...)`. Quester on PD uses the wayland QPA, so Qt's
   kqueue dispatcher runs and **the dispatch main queue is never drained** — a
   dispatch-based handler would sit dead. Use
   `notify_register_file_descriptor(name, &fd, 0, &token)` and hand `fd` to a
   `QSocketNotifier`.
3. The fd is a **trap for the impatient**: it stays readable until the state is
   acknowledged, so a `while (read(fd) > 0)` drain loop blocks the whole Qt event
   loop on the first post — measured 2026-12-17: the app stopped ticking and
   never saw another change, which looked exactly like "the fd woke once and
   never again". Set `O_NONBLOCK`, read once, then `notify_get_state(token, …)`
   to acknowledge; the next post then arrives.

**Safety net — poll the preference file.** A change that never posts (a hand
edit, a theme file swap) must still land, so `PdSchemeWatcher` also ticks a 1 s
timer whose handler first `stat()`s the global-domain plist and only re-reads
when its mtime or size moved (one syscall per second when idle). Measured: eight
alternating Settings-path flips, all followed within ~1 s
(`/tmp/opencode/pd-flip8.sh`).

**Testing the Settings path without a human.** `/tmp/opencode/pd-flip.m`
replicates `SettingsView.m:934-937` exactly — `CFPreferencesSetAppValue` +
`CFPreferencesAppSynchronize` on `kCFPreferencesAnyApplication`, then the
Foundation distributed post — so a live flip is scriptable. A raw plist rewrite
is *not* equivalent: it skips the post, so the desktop chrome stays put while
Quester follows.

**Debug-harness caveat.** `QQuickWindow::grabWindow()` taken while the Material
style is being rebuilt stalls PD's Vulkan render loop after a couple of frames
(measured: two live shots, then the event loop went silent). The live-flip shot
hook is therefore behind `QUESTER_LIVE_SHOTS` of its own and off for the startup
shot set.

**Cache rule (measured).** `CFPreferencesCopyAppValue` caches in-process: after
another process wrote the plist, a plain re-read still returned the old value;
the same read *after* `CFPreferencesAppSynchronize(domain)` returned the new one.
So every refresh must be synchronize-then-read, which is exactly what
`NSAppearance.m` and `controlAccentColor` do.

**HOME caveat.** PD's CF resolves the user domain through
`getpwuid(getuid())->pw_dir`, not `$HOME` (probe: `$HOME` was a temp dir, the
read still returned the real `AppleAccentColor=5`). A temp-`HOME` test run
therefore still sees the real desktop's appearance — desirable here, but it means
temp `HOME` is *not* preference isolation.

**What this replaces.** The last three `setEnvIfUnset` calls of
`applyPureDarwinEnvironment()` in `src/main.cpp` (`MATERIAL_THEME=Dark`,
`_ACCENT=#0078d4`, `_FOREGROUND=#ffffff`) and the same keys in
`puredarwin/net.helltop.quester.plist.in:85-91` hard-wire a dark, Windows-blue
app onto a light, purple desktop. Style env vars alone cannot produce light
either: forcing `MATERIAL_THEME=Light` + `FOREGROUND=#000000` on the installed
bundle left every surface dark — across the 32 000 px header band the brightest
pixel was 26/255 and none exceeded 180 — because `qml/main.qml:29-47` supplies
the dark fallbacks whenever `QUESTER_NO_PLATFORM_THEME=1`. Light mode has to come
from the QML side through `SystemTheme.colorSchemeDark`, which is what §4 wires.

## Verification

- `qmllint` clean; `ctest` 7/7; NAV-PROBE 22/22 lines.
- Offscreen (software backend) shot sets, dark and forced-light, desktop
  800×600 and phone 412×892: header, drawer, footer, album detail, visualizer;
  icon luminance sampled in footer/header crops (gate: icon pixels within 15% of
  `themeTextColor` luminance on both schemes). This gate is now possible on the
  software backend because style colorization happens on the CPU.
- Tint-wiring probe as a regression test: rerun the shots with
  `QT_QUICK_CONTROLS_MATERIAL_FOREGROUND=#00ff00` and assert green pixels appear
  in header *and* footer icon crops and nowhere else.
- RHI shot set (Xvfb + `QSG_RHI_BACKEND=opengl` + llvmpipe, recipe in the ops
  ledger) to cover the standalone `isMask` icons.
- PureDarwin guest: build on-branch, 10/10 grabs on the RHI/vulkan path,
  NAV-PROBE parity, then restore `/Applications/Quester.app` to v1.7.0.
- PureDarwin appearance gate: with the desktop as configured (light,
  `AppleAccentColor=5`), a clean-environment run must come up light with a
  purple accent — no `QT_QUICK_CONTROLS_MATERIAL_*` in the environment at all.
  Sample the header/footer crops and require the surface luminance to sit in the
  `windowBackgroundColor` light band (≈237/255) with icon pixels within 15% of
  `themeTextColor`. Then flip `AppleInterfaceStyle` to `Dark` in the guest's
  global domain, and confirm the running app follows without a restart (the
  notify-fd path); restore it afterwards.
- Software-backend shots still captured for layout regressions, with the icon
  color caveat excluded from the gate.

## Left to the builder

- Exact light palette hexes (match Material light tones already computed by
  `materialpalette.cpp` where possible).
- Whether `AppleInterfaceThemeChangedNotification` links on PD; activate-poll
  fallback is acceptable.
- Menu-bar accelerator loss: acceptable as-is, revisit only if complained about.
