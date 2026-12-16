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

### 1. Bundled symbolic icon theme + mask tinting (icon strategy B)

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
- `qml/MIcon.qml`: off-Android branch becomes
  `Kirigami.Icon { source: root.breezeName + "-symbolic"; isMask: true; color: root.color }`.
  `breezeName: "playlist-editor"` becomes `"view-media-playlist"` at its use
  site. Android branch (font glyph) untouched.
- Known limitation, documented in code: the software render backend has no
  mask shader, so headless/offscreen shots show the bundled artwork's own
  (dark) color. Visual gates for icon tint therefore run on the RHI recipe
  (Xvfb + `QSG_RHI_BACKEND=opengl` + llvmpipe, recorded in the ops ledger);
  real users on PD/Windows/Linux-desktop are all RHI.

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
  - PD/macOS (`systemtheme_apple.cpp`, new): `AppleInterfaceStyle` global
    preference read at startup ("Dark" → dark) and re-read on application
    activate; live distributed notification
    `AppleInterfaceThemeChangedNotification` via CoreFoundation when
    available, activate-poll otherwise.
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

## Verification

- `qmllint` clean; `ctest` 7/7; NAV-PROBE 22/22 lines.
- RHI shot sets (Xvfb recipe) dark and forced-light, desktop 800×600 and phone
  412×892: header, drawer, footer, album detail, visualizer; icon luminance
  sampled in footer/header crops (gate: icon pixels within 15% of
  `themeTextColor` luminance on both schemes).
- PureDarwin guest: build on-branch, 10/10 grabs on the RHI/vulkan path,
  NAV-PROBE parity, then restore `/Applications/Quester.app` to v1.7.0.
- Software-backend shots still captured for layout regressions, with the icon
  color caveat excluded from the gate.

## Left to the builder

- Exact light palette hexes (match Material light tones already computed by
  `materialpalette.cpp` where possible).
- Whether `AppleInterfaceThemeChangedNotification` links on PD; activate-poll
  fallback is acceptable.
- Menu-bar accelerator loss: acceptable as-is, revisit only if complained about.
