# NytheraLib modular architecture and coordinated migration

**Approved design · 14 December 2026 · Implementation pending**

NytheraLib will provide separately linkable shared libraries with individual pkg-config interfaces. Applications select the capabilities they consume. A music player can use media metadata without a PDF parser, and Shell can use image decoding without the metadata service.

## Approved scope

- Adopt the eleven [module areas](#31-approved-modules). Split Metadata into **Metadata Core, Document, Media and Image** during this migration. The ten other modules plus these four give **14 shared libraries**. Metadata Core is distinct from Nythera Core.
- Build split packages from **one PKGBUILD and one AUR package base**. Keep one NytheraLib project version and independent SONAMEs for each library.
- Transition Lib, Shell and Files together. Replace the aggregate interface directly. No legacy binaries, compatibility layers or transitional metapackages.
- Correct the application ownership and public API issues in the [original audit](NYTHERA-ARCHITECTURE-AUDIT.md) as part of the same migration.
- Keep the development workflow, branches and release commands. **Shell AUR publication stays disabled.**

The [Knowledge Base decision](../../nythera-knowledge-base/lib/decisions.md#modular-nytheralib) records the agreement. Sections 1–2 describe the rationale and pre-migration baseline. Sections 3–11 describe the boundaries and technical options. Sections 12–13 cover the [migration](#12-coordinated-migration-plan) and open details. Examples of names, dependency edges, implementation techniques, validation and future application needs are illustrative.

---

# 1. What Qt gets right

Qt distinguishes foundational modules from specialised capabilities. Qt Core provides non-graphical functionality, while GUI, Widgets, Network, Multimedia, PDF and other modules provide progressively more specialised functionality.

An application selects the modules it requires, and the build system resolves their dependencies.

For example, a Qt Widgets application automatically receives the necessary lower-level GUI and Core functionality without having to consume every other Qt module.

References:

- [Qt modules and their responsibilities](https://doc.qt.io/qt-6/qtmodules.html)
- [Qt module consumption and transitive dependencies](https://doc.qt.io/qt-6/cmake-get-started.html)

The architectural principles worth adopting are:

| Qt principle | Nythera equivalent |
|---|---|
| Common non-graphical foundation | Nythera Core |
| Shared graphical infrastructure | Nythera GUI |
| Reusable interface components | Nythera Widgets |
| Independently consumable services | Network, Metadata, Imaging, etc. |
| Explicit application dependencies | Individual pkg-config modules |
| Transitive dependency resolution | Meson and pkg-config |
| Consistent ecosystem releases | Coordinated NytheraLib version |
| Optional specialised functionality | Separately installable modules |

There is no requirement to introduce Qt, CMake, a meta-object compiler, a new programming model or a complex plugin framework to achieve this.

Nythera already has much of the functionality required. The work is primarily establishing and enforcing the boundaries around it.

---

# 2. Current architecture and verified dependency costs

## 2.1 Current consumption model

Today, consumption is broadly structured like this:

```text
                 Nythera Shell
                       │
                       │
                 nythera-lib.pc
                       │
                       ▼
              libnythera_lib.so.1
                       ▲
                       │
                 nythera-lib.pc
                       │
                  Nythera Files
```

The shared library includes almost every subsystem.

```text
libnythera_lib.so.1
│
├── Application infrastructure
├── Configuration
├── Logging and utilities
├── Internationalisation
├── Wayland
├── Rendering
├── UI components
├── Theme generation
├── Networking
├── Network discovery
├── Filesystem services
├── Image decoding and encoding
├── Thumbnails
├── Document metadata
├── Multimedia metadata
├── Checksums
└── Shell-specific infrastructure
```

The current implementation defines one principal shared-library target using an aggregate dependency collection.

- [Shared-library definition](../meson.build#L608-L617)
- [Aggregate system dependencies](../meson.build#L530-L558)
- [Public pkg-config declaration](../meson.build#L679-L691)

There is one especially useful exception. The separate `nythera-checksum` static library already enables privileged Files helpers to consume checksum infrastructure independently.

That demonstrates the viability of selective consumption within the existing project.

## 2.2 Measured dependency relationships

I inspected the existing compiled binaries and recursively examined their ELF dependency relationships using the host's installed library cache.

### Verified current state

| Measurement | Result |
|---|---:|
| Direct dependencies of `libnythera_lib.so.1` | 40 |
| Recursively reachable external libraries from Lib | 172 |
| Recursively reachable external libraries from Shell, including current Lib dependencies | 194 |
| Recursively reachable external libraries from Files, including current Lib dependencies | 174 |
| Nythera metadata symbols imported by Shell | 0 |
| Nythera metadata symbols imported by Files | 9 |

These are dependency graph measurements on the current development machine. They exclude the NytheraLib binary itself from the external-library totals.

They are particularly interesting because they demonstrate that Shell currently inherits a substantial collection of functionality that it does not directly consume.

## 2.3 Estimated impact of separating metadata alone

I modelled removing the following direct dependencies from the main library's dependency graph:

- FFmpeg's `libavformat`, `libavcodec` and `libavutil`.
- Exiv2.
- Poppler GLib.
- libarchive.
- SQLite.
- GdkPixbuf.

The model retained dependencies still reachable through other libraries.

For example, GdkPixbuf remained reachable through other functionality. The calculation therefore does not assume that every dependency declared by the metadata subsystem disappears completely.

| Dependency graph | Current | Modelled without metadata dependencies | Difference |
|---|---:|---:|---:|
| Lib external dependency closure | 172 | 86 | −50% |
| Shell external dependency closure | 194 | 118 | −39% |

```text
Current Lib           ██████████████████████████████████ 172
Without metadata      █████████████████                  86

Current Shell         ███████████████████████████████████████ 194
Without metadata      ████████████████████████                118
```

**This is the strongest quantitative evidence supporting modularisation.**

It is an estimate based on the existing ELF dependency graph. No modular binary was built, so the figures do not establish the final dependency count, memory savings or startup improvement.

Files would continue to require metadata, making the equivalent reduction inapplicable to its normal full-featured application.

The future Music Player and Image Viewer could benefit considerably from finer separation within metadata itself.

---

# 3. Approved module architecture

## 3.1 Approved modules

The eleven areas below define ownership. The four interfaces in the Metadata row are independent link targets. All pkg-config names are working examples.

| Module | pkg-config | Principal responsibilities |
|---|---|---|
| **Core** | `nythera-core` | Logging, timers, scheduling, utilities, application identity, paths, internationalisation |
| **Config** | `nythera-config` | TOML, persistence, validation, monitoring, state and configuration mechanics |
| **Filesystem** | `nythera-filesystem` | Filesystem helpers, scanning, watching, file information and storage identity |
| **Network** | `nythera-network` | HTTP, downloads, URI processing and networking infrastructure |
| **Discovery** | `nythera-discovery` | Network discovery and protocol-specific discovery services |
| **Imaging** | `nythera-imaging` | Image decoding, encoding, resizing, transformations and CPU-side image processing |
| **Metadata** | `nythera-metadata-core`, `nythera-metadata-documents`, `nythera-metadata-media`, `nythera-metadata-images` | Shared requests, scheduling, cache and capabilities, plus three independent extractors |
| **Theme** | `nythera-theme` | Colour science, palettes, theme resolution and reusable appearance infrastructure |
| **GUI** | `nythera-gui` | Wayland, OpenGL ES, rendering, scene graph, input, animations and graphical lifecycle |
| **Widgets** | `nythera-widgets` | Controls, layouts, popups, tooltips, general dialogs and interaction components |
| **File Dialogs** | `nythera-filedialogs` | File selection interfaces, file artwork, file entry controls and thumbnail integration |

The existing static checksum path for Files helpers is separate from this count. Resource packaging and the internal placement of smaller utilities remain implementation details. The planned applications illustrate uses of the modules. They add no playback or intelligence module to this migration.

## 3.2 Proposed dependency architecture

The intended direction is from specialised modules towards more general infrastructure.

```mermaid
flowchart BT
    Core["Nythera Core"]
    Config["Nythera Config"]
    Filesystem["Nythera Filesystem"]
    Network["Nythera Network"]
    Discovery["Nythera Discovery"]
    Imaging["Nythera Imaging"]
    Metadata["Metadata Core"]
    Document["Document Metadata"] --> Metadata
    Media["Media Metadata"] --> Metadata
    Image["Image Metadata"] --> Metadata
    Theme["Nythera Theme"]
    GUI["Nythera GUI"]
    Widgets["Nythera Widgets"]
    Dialogs["Nythera File Dialogs"]

    Config --> Core
    Filesystem --> Core
    Network --> Core
    Discovery --> Network
    Imaging --> Core
    Metadata --> Filesystem
    Theme --> Core
    Theme --> Config
    GUI --> Core
    GUI --> Imaging
    Widgets --> GUI
    Widgets --> Theme
    Dialogs --> Widgets
    Dialogs --> Filesystem
```

Arrows mean **depends on**.

This is the proposed target architecture after refactoring. Several of these relationships cannot be established cleanly with the current implementation.

The diagram also omits incidental external dependencies and optional integrations for readability.

### Dependency rules

| Module | Permitted principal Nythera dependencies | Should avoid requiring |
|---|---|---|
| Core | None | Graphics, HTTP, application configuration, media |
| Config | Core | Wayland, widgets, rendering, Shell |
| Filesystem | Core | Graphics, metadata extraction |
| Network | Core | UI, media processing |
| Discovery | Network, Core | Widgets, rendering |
| Imaging | Core | GPU contexts, windows, widgets |
| Metadata Core | Filesystem, Core | Extractor libraries, graphical display or GPU context |
| Document / Media / Image Metadata | Metadata Core | Sibling extractors |
| Theme | Core, Config | Mandatory HTTP, Shell state, widget implementations |
| GUI | Core, Imaging | Filesystem browsing, metadata, application policy |
| Widgets | GUI, Theme | Full application configuration or file browsing |
| File Dialogs | Widgets, Filesystem | Files application workflows |

There may be additional justified dependencies as implementation proceeds. The primary invariant should be that dependencies form an acyclic graph with a clearly understood purpose.

---

# 4. Detailed module assessment

## 4.1 Nythera Core

```text
libnythera_core.so
nythera-core.pc
```

Core should be an appropriate dependency for a non-graphical Nythera application.

### Initial candidates

- [Logging](../src/core/log.cpp)
- [Timers](../src/core/timer_manager.cpp)
- [Deferred calls](../src/core/deferred_call.cpp)
- [Process infrastructure](../src/core/process)
- [Inotify infrastructure](../src/core/inotify)
- [Work scheduling](../src/core/files/work_scheduler.cpp)
- [String utilities](../src/util/string_utils.cpp)
- [Fuzzy matching](../src/util/fuzzy_match.cpp)
- [Internationalisation](../src/i18n/i18n_service.cpp)
- Generic CLI parsing.
- General application identity and resource paths.

### Existing coupling

The current [main loop](../src/app/main_loop.cpp#L6-L7) directly integrates Wayland connections and surfaces.

Consequently, moving the entire `src/app/` directory into Core would introduce a graphical dependency into the foundational library.

I recommend separating the generic event and poll infrastructure from the graphical main-loop integration.

```text
Core
├── PollSource
├── Timer management
├── Deferred work
├── Event scheduling
└── Generic event loop facilities

GUI
├── Wayland event integration
├── Surface lifecycle
├── Rendering scheduling
└── Graphical main-loop behaviour
```

This would be particularly valuable if Instinct eventually operates as a background service.

### Application independence

Applications supply identity, storage scope and asset locations. Keep shared resource lookup independent of the application bundle.

- Replace the closed Shell/Files [application enumeration](../src/config/application_paths.h#L9-L17).
- Replace the binary [asset selection mechanism](../src/core/files/resource_paths.cpp#L224).
- Parameterise [single-instance locking](../src/app/single_instance_lock.cpp#L115).
- Remove Shell's hardcoded [internal application metadata](../src/system/internal_app_metadata.cpp#L11-L18).

A new application should be able to supply its identity and resource locations through the public API without requiring a Lib source change.

---

## 4.2 Nythera Config

```text
libnythera_config.so
nythera-config.pc
```

This module requires substantial ownership correction before it can become genuinely independent.

### What belongs here

- TOML parsing.
- Comment-preserving edits.
- Configuration merging.
- Source and origin tracking.
- Schema validation.
- Atomic persistence.
- Rollback mechanisms.
- Configuration file monitoring.
- State storage.
- Generic migration infrastructure.

These are already well represented in Lib.

References:

- [TOML persistence](../src/config/toml_persistence.h)
- [Configuration monitoring](../src/config/config_monitor.h)
- [Configuration merging](../src/config/config_merge.h)
- [Declarative schema infrastructure](../src/config/schema/declarative_schema.h)

### Shell responsibilities to move out of Lib

- Bar settings.
- Dock configuration.
- Widget configuration.
- Lockscreen configuration.
- Screen Wrap settings.
- Shell-specific migrations.
- Plugin configuration semantics.
- Desktop session behaviour.

The current [configuration types](../src/config/config_types.h) and [configuration migrations](../src/config/config_migrations.cpp) contain much of this policy.

### Verified dependency obstacles

Current configuration implementation depends directly on:

- [UI styling](../src/config/config_types.h#L9)
- [Wayland connection definitions](../src/config/config_types.cpp#L7)
- [Rendering colour infrastructure and UI palettes](../src/config/schema/declarative_schema.cpp#L7-L8)
- [File display formatting](../src/config/schema/declarative_schema.cpp#L230)

This means that simply moving `src/config/` into `libnythera_config.so` would reproduce the existing coupling.

### Recommendation

Keep generic schema mechanics in Config. Move [Shell configuration resolution](../src/config/config_service.cpp#L389-L394), application serialization and [Shell migrations](../src/config/config_migrations.cpp#L1571-L1690) into Shell. Consolidate the [Files-specific validator](../src/config/files_config_validator.cpp#L7-L14) with [Files settings](../../nythera-files/src/filemanager/config/file_manager_settings.cpp#L189-L201). Files retains its own schema, shortcuts, standalone fallback and optional appearance inheritance.

Application-supplied validation extensions are one possible implementation.

For example, a colour validator would be supplied by the appearance subsystem where required. A Files-specific date-format validator would come from Files or the filesystem module.

Config should be capable of validating a headless application's configuration without requiring a renderer.

This preserves the established [configuration persistence agreements](../../nythera-knowledge-base/lib/configuration.md).

---

## 4.3 Nythera Filesystem

```text
libnythera_filesystem.so
nythera-filesystem.pc
```

This is one of the more straightforward service modules.

### Responsibilities

- [Directory scanning](../src/core/files/directory_scanner.cpp)
- [File watching](../src/core/files/file_watcher.cpp)
- [Storage identity](../src/core/files/storage_identity.cpp)
- [File display formatting](../src/core/files/file_display_format.cpp)
- Filesystem information.
- Directory metadata.
- GIO-backed filesystem helpers.

This module would be useful to Files, Music Player and Image Viewer, independently of whether they use Lib's file dialogs.

It could also support future document indexing or background tasks.

### Ownership boundary

Nythera Files should retain:

- File operation workflows.
- Undo and redo policy.
- Privilege escalation.
- Administrative helpers.
- Navigation history.
- Tab and pane management.
- Application-specific search and indexing behaviour.

The existing separation outlined in the [Files architecture](../../nythera-knowledge-base/files/architecture.md) should remain intact.

---

## 4.4 Nythera Network and Discovery

```text
libnythera_network.so
libnythera_discovery.so
```

Network and Discovery are separate modules. An HTTP consumer can omit discovery protocols.

### Network

- [HTTP client](../src/net/http_client.cpp)
- [HTTP poll integration](../src/net/http_client_poll_source.h)
- URI processing.
- Downloads.
- General network requests.

### Discovery

- [Network discovery services](../src/net/discovery)
- Network interface enumeration.
- Avahi integration.
- WS-Discovery.
- Discovery-specific XML processing.
- Existing discovery adapters.

The current implementation demonstrates why these are different capabilities.

Shell consumes the HTTP client. Files additionally consumes a collection of network discovery interfaces.

A Music Player may eventually require HTTP downloads, streaming services, internet radio or album artwork without needing desktop network enumeration.

Similarly, a future Image Viewer could support remote image retrieval without inheriting discovery functionality.

### Existing coupling

[HTTP client declarations](../src/net/http_client.h#L5) currently expose curl definitions in the public header.

That is reasonable during initial separation. Longer-term encapsulation could reduce the amount of external implementation detail exposed to consumers.

Discovery also directly uses libxml2 through [WS-Discovery](../src/net/discovery/ws_discovery_protocol.cpp#L7-L8) and other adapters.

I would avoid making libxml2 a mandatory dependency of a basic HTTP consumer solely because both capabilities currently live under `src/net/`.

---

## 4.5 Nythera Imaging

```text
libnythera_imaging.so
nythera-imaging.pc
```

This should become one of the most valuable modules for the planned application ecosystem.

### Responsibilities

- [Image decoding](../src/render/core/image_decoder.cpp)
- [Image encoding](../src/render/core/image_encoder.cpp)
- [Image resizing](../src/render/core/image_resize.cpp)
- [Image effects](../src/render/core/image_effects.cpp)
- Image orientation.
- CPU-side thumbnails.
- Image format support.
- SVG rasterisation where appropriate.

The existing [ImageDecoder interface](../src/render/core/image_decoder.h#L9-L52) already provides a useful starting point because it operates with CPU-side image data.

### Dependencies

Potential external dependencies include:

- WebP.
- JPEG XL.
- Wuffs.
- stb.
- HEIF support.
- Cairo and librsvg for SVG rasterisation.
- zlib.

The initial version could retain these format dependencies as a cohesive image-processing collection.

Separating each individual codec immediately would introduce considerable implementation and packaging complexity.

### Critical boundary

Imaging should work without a Wayland display, EGL context or GPU.

```text
Nythera Imaging
    │
    ├── Decode image
    ├── Resize image
    ├── Apply orientation
    ├── Transform pixels
    └── Encode image
            │
            ▼
       CPU image data
            │
            ▼
       Nythera GUI
            │
            └── Upload texture and render
```

This would support applications performing background image processing, album-art management and preview generation without requiring a graphical environment for those operations.

### Existing obstacles

[ImageFileLoader](../src/render/core/image_file_loader.cpp) currently crosses into directory scanning and SVG handling.

[Image effects](../src/render/core/image_effects.h) use rendering colour definitions.

These dependencies can be resolved by owning neutral colour and pixel types at a sufficiently low level and separating filesystem-specific loading adapters where necessary.

---

## 4.6 Metadata Core, Document, Media and Image

All four libraries ship in the coordinated migration. Only the selected extractors bring their format dependencies. The shared service can be consumed without linking any extractor.

| Module | Example pkg-config name | Responsibility and current dependency candidates |
|---|---|---|
| Metadata Core | `nythera-metadata-core` | Requests, scheduling, cache and capabilities. GIO, SQLite and shared work scheduling. |
| Document Metadata | `nythera-metadata-documents` | PDF, office and text extraction. Poppler, libarchive and libxml2. |
| Media Metadata | `nythera-metadata-media` | Audio and video metadata. FFmpeg. |
| Image Metadata | `nythera-metadata-images` | Image metadata. Exiv2 and GdkPixbuf. |

The [current target](../meson.build#L515-L530) groups all dependencies. The [service](../src/core/files/metadata/service.h) already accepts a [shared scheduler](../src/core/files/metadata/service.cpp#L67-L71). The [dispatcher](../src/core/files/metadata/extract.cpp#L301-L302) calls both extraction paths directly, while [media.cpp](../src/core/files/metadata/media.cpp#L5-L12) combines image and media processing.

Separate the image and media implementations and remove the service's direct calls to concrete extractors. Keep [capability reporting](../src/core/files/metadata/capabilities.h) consistent with the extractors available to the consumer. Files retains all three. Explicit registration by the application is one possible implementation. The binding mechanism remains open.

---

## 4.7 Nythera Theme

```text
libnythera_theme.so
nythera-theme.pc
```

This module should preserve a consistent Nythera identity across applications.

### Responsibilities

- Colour representation and conversion.
- Palette generation.
- Material colour utilities.
- Contrast calculations.
- Palette transformations.
- Scheme management.
- Resolved appearance values.
- Shared semantic styling tokens.

### Existing coupling

The current [ThemeService](../src/theme/theme_service.h#L26-L66) depends on configuration, HTTP infrastructure and animation facilities.

Its implementation also uses:

- Image decoding.
- Wallpaper-derived colours.
- Day/night scheduling.
- Application icon colourisation.
- Checksums.
- Remote palette retrieval.

[ThemeService implementation](../src/theme/theme_service.cpp#L1-L19)

This means that directly converting the existing theme directory into its own library would still cause applications using ordinary theme functionality to inherit networking and other unrelated dependencies.

### Recommendation

Separate fundamental appearance resolution from optional integration.

```text
Theme
├── Colour and palette calculations
├── Scheme resolution
├── Shared appearance values
└── Theme configuration

Optional integrations
├── Network palette retrieval
├── Wallpaper colour extraction
├── Animated transitions
└── Shell appearance management
```

Some of these integrations can initially be application-owned adapters.

The core Theme module should be capable of providing a complete local appearance without an HTTP client.

### Public API correction

The previous audit identified four public `ThemeService` methods that are implemented by Shell:

- `toggleLightDark()`
- `cycleMode()`
- `registerIpc()`
- `saveWallpaperPaletteAsCustom()`

The implementations are in:

- [Shell theme actions](../../nythera-shell/src/theme/theme_service_shell.cpp)
- [Shell IPC registration](../../nythera-shell/src/theme/theme_service_ipc.cpp)

Move these four declarations and their application behaviour to a Shell-owned interface. The installed Theme API must link independently of Shell. Keep palette calculations and shared appearance resolution in Lib.

### Material Color Utilities

There is another important boundary here.

Lib currently installs Material Color Utilities headers specifically because Shell's template renderer consumes them.

- [Lib installation arrangement](../meson.build#L628-L668)
- [Shell template engine](../../nythera-shell/src/theme/template_engine.cpp#L7-L13)

Initially, these should be attached to the Theme module's implementation or explicit integration interface rather than propagated through every Nythera pkg-config module.

Longer term, a stable Nythera colour interface could reduce Shell's reliance on the underlying vendored implementation.

---

## 4.8 Nythera GUI

```text
libnythera_gui.so
nythera-gui.pc
```

GUI combines Wayland, rendering and the scene graph.

Although they are individually recognisable subsystems, their current implementation is closely integrated, and all planned graphical applications are expected to use the same underlying platform.

### Responsibilities

- Wayland connections.
- Surfaces and toplevel windows.
- EGL and OpenGL ES.
- Scene graph.
- Render targets.
- Text and glyph rendering.
- Texture management.
- Graphical input.
- Animations.
- Graphical event-loop integration.
- Render extensions.

### Why these should remain together initially

The current [Wayland Surface](../src/wayland/surface.h#L4-L6) depends directly on rendering infrastructure.

The [input dispatcher](../src/render/scene/input_dispatcher.cpp#L6) depends on the Wayland text input service.

The [text input service](../src/wayland/text_input_service.h#L3) uses a UI text-input interface.

Creating separate Wayland, scene graph, OpenGL and rendering binaries immediately would require additional interface design with limited demonstrated benefit for current consumers.

Internal subsystem boundaries should remain, while the library provides one cohesive graphical runtime.

### Existing extension mechanisms

Continue using:

- [Render extensions](../src/render/backend/render_backend.h#L244-L260)
- [Application-specific drawing nodes](../src/render/scene/custom_draw_node.h)
- Wayland extensions.

These already allow Shell and Files to provide their own specialised behaviour without expanding the general rendering API for each new use case.

### Application independence corrections

Before separation:

- Remove the hardcoded Shell [toplevel application ID](../src/wayland/toplevel_surface.h#L41).
- Provide explicit font failure policy instead of [checking Files asset selection](../src/render/render_context.cpp#L124-L132).
- Replace Shell configuration dependencies in wallpaper and transition rendering with neutral rendering parameters.

---

## 4.9 Nythera Widgets

```text
libnythera_widgets.so
nythera-widgets.pc
```

This would be the principal interaction toolkit for future Nythera applications.

### Responsibilities

- Buttons.
- Labels.
- Sliders.
- Toggles.
- Inputs.
- Layouts.
- Virtualised lists and grids.
- Tooltips.
- Context menus.
- General dialogs.
- Colour pickers.
- Calendar views.
- Scrolling and navigation.
- Shared interaction primitives.

It should depend primarily on GUI and Theme.

### The most important coupling problem

There is an existing circular relationship between general controls and file-related UI.

For example:

- [Button](../src/ui/controls/button.cpp#L10) includes `FileIcon`.
- [ContextMenu](../src/ui/controls/context_menu.cpp#L9) includes `FileIcon`.
- [SearchPicker](../src/ui/controls/search_picker.cpp#L7) includes `FileIcon`.

`FileIcon` itself uses directory metadata, file artwork and filesystem-specific behaviour.

[FileIcon implementation](../src/ui/dialogs/file_icon.h#L3-L29)

If the current directories were separated literally, the dependency would become:

```text
Widgets ───────► File Dialogs
   ▲                  │
   └──────────────────┘
```

That would undermine independent consumption.

### Recommended correction

Establish a general-purpose icon presentation component that supports the functionality required by controls.

```text
Widgets
├── Icon presentation
├── Application icon presentation
├── Button
├── Search picker
└── Context menu

File Dialogs
├── File-specific icon resolution
├── Directory metadata
├── File artwork
└── File selection interface
```

The existing visual behaviour should be preserved. The objective is for a button that displays an application icon to avoid requiring a complete file selection subsystem.

### Configuration coupling

Popup shadows and appearance also need neutral shared types.

Currently, [ContextMenuPopup](../src/ui/controls/context_menu_popup.h#L83) and [PopupChrome](../src/ui/popup_chrome.h#L51) accept `ShellConfig::ShadowConfig`.

The intended result would be a reusable shadow style or resolved appearance contract supplied by Theme, with each application determining its configuration source.

---

## 4.10 Nythera File Dialogs

```text
libnythera_filedialogs.so
nythera-filedialogs.pc
```

This module should provide reusable file interaction functionality without requiring the Nythera Files application.

### Responsibilities

- Opening files.
- Saving files.
- Directory selection.
- File entry rows and tiles.
- File-specific icons.
- File artwork.
- File selection views.
- File-dialog-specific thumbnail integration.

This remains an appropriate Lib responsibility.

The Music Player and Image Viewer would both benefit from a shared native selection interface. A future editor or document application could use exactly the same components.

It should be possible to consume these dialogs without adopting Files' pane controllers, navigation model, privileged helpers, search workflow or file operation engine.

---

# 5. Thumbnail architecture deserves particular attention

The current [ThumbnailService](../src/render/core/thumbnail_service.h) crosses several module boundaries.

It combines:

- Polling and scheduling.
- File discovery.
- Image decoding.
- Cache lookup and persistence.
- GPU texture management.
- Graphical result delivery.

Its implementation includes [filesystem, rendering, image and codec infrastructure](../src/render/core/thumbnail_service.cpp#L1-L33).

I recommend separating its internal responsibilities along this boundary:

```text
              Thumbnail request
                      │
                      ▼
           CPU thumbnail processing
           ├── File access
           ├── Cache lookup
           ├── Decode
           ├── Resize
           └── Cache persistence
                      │
                      ▼
                Image result
                      │
                      ▼
             GUI texture adapter
           ├── Texture upload
           ├── GPU lifetime
           └── Display integration
```

Initially, CPU thumbnail processing could be provided through Imaging and Filesystem integration, while the GPU-facing adapter remains in GUI or File Dialogs as appropriate.

Thumbnail processing stays within the approved module set.

The existing freedesktop PNG and Shell WebP cache policies must remain distinct, as established by the [Knowledge Base thumbnail decision](../../nythera-knowledge-base/lib/decisions.md#thumbnails).

---

# 6. Application consumption model

The following represents my proposed target for the existing and planned applications.

These are anticipated requirements. Music Player, Image Viewer and Instinct have not yet established equivalent implementation contracts to Shell and Files.

### Legend

- **●** Expected requirement
- **○** Optional or feature-dependent
- **—** No inherent requirement

| Module | Shell | Files | Music Player | Image Viewer | Instinct |
|---|:---:|:---:|:---:|:---:|:---:|
| Core | ● | ● | ● | ● | ● |
| Config | ● | ● | ● | ● | ● |
| Filesystem | ● | ● | ● | ● | ○ |
| Network | ● | ● | ○ | ○ | ○ |
| Discovery | ○ | ● | ○ | — | — |
| Imaging | ● | ● | ● | ● | — |
| Metadata Core | — | ● | ● | ● | ○ |
| Document metadata | — | ● | — | — | — |
| Media metadata | — | ● | ● | — | — |
| Image metadata | — | ● | ○ | ● | — |
| Theme | ● | ● | ● | ● | ○ |
| GUI | ● | ● | ● | ● | ○ |
| Widgets | ● | ● | ● | ● | ○ |
| File Dialogs | ● | ● | ● | ● | — |
| Audio playback, future | — | — | ● | — | — |

Each extractor depends on Metadata Core and can be selected independently of the other two.

## Nythera Shell

Shell would continue to be a substantial graphical consumer.

Its clearest immediate benefit would be eliminating unnecessary metadata extraction dependencies while retaining desktop rendering, networking, styling, file dialogs and existing services.

Shell-specific configuration and desktop orchestration would return to Shell ownership.

## Nythera Files

Files would remain the broadest consumer.

It would likely use nearly every initial module, so its principal benefits would be architectural clarity, independent testing, reduced rebuilds where boundaries permit and better isolation of its privileged helpers.

There is no expectation that Files must become dramatically smaller for the migration to be worthwhile.

## Nythera Music Player

A music application could consume:

```text
Core
Config
Filesystem
Imaging
Theme
Widgets
File Dialogs
Metadata Core + Media Metadata
Audio Playback
Network, if required
```

It should not inherit PDF parsing, office document extraction or network discovery simply because these are capabilities available elsewhere in Nythera.

I would delay establishing the shared audio playback implementation until the Music Player's actual playback backend, media library and streaming requirements are settled.

MPRIS integration, audio visualisation and audio playback are distinct responsibilities.

## Nythera Image Viewer

An image viewer could consume:

```text
Core
Config
Filesystem
Imaging
Theme
GUI
Widgets
File Dialogs
Metadata Core + Image Metadata
```

It should be possible to open photographs, display EXIF information and perform image operations without requiring FFmpeg, document extraction or HTTP facilities unless its feature set explicitly requires them.

## Nythera Instinct

The [Knowledge Base concept](../../nythera-knowledge-base/shell/concepts.md#nythera-instinct-working-title) describes Instinct as an early adaptive intelligence concept, initially centred on Shell, with its architecture still open.

One potential implementation would be a background service.

```text
Instinct service
├── Core
├── Config
├── Optional persistence
└── Adaptive intelligence implementation
```

Graphical integration could remain in the consuming applications.

```text
Shell ──────┐
Files ──────┼──── Instinct service
Music ──────┘
```

This is an architectural possibility rather than a decision about how Instinct should be implemented.

The important point is that the new modular architecture would accommodate either an independent service or application-integrated intelligence without forcing it to load a graphical desktop stack.

---

# 7. Build system and pkg-config architecture

## 7.1 Proposed repository organisation

The project retains one repository and Meson build. The directory layout below is illustrative.

For example:

```text
nythera-lib/
├── VERSION
├── meson.build
├── meson_options.txt
├── justfile
├── assets/
├── protocols/
├── src/
│   ├── core/
│   ├── config/
│   ├── filesystem/
│   ├── network/
│   ├── discovery/
│   ├── imaging/
│   ├── metadata/
│   ├── theme/
│   ├── gui/
│   ├── widgets/
│   └── filedialogs/
├── tests/
├── packaging/
└── tools/
```

This is a possible eventual directory layout.

I would initially establish Meson target ownership using the existing source locations. Moving hundreds of files at the same time as changing dependency boundaries would make review, regression diagnosis and historical tracking unnecessarily difficult.

Physical reorganisation can follow once the module boundaries are stable.

## 7.2 Proposed installation layout

```text
$HOME/.local/opt/nythera-lib/
├── lib/
│   ├── libnythera_core.so.1
│   ├── libnythera_config.so.1
│   ├── libnythera_filesystem.so.1
│   ├── libnythera_network.so.1
│   ├── libnythera_discovery.so.1
│   ├── libnythera_imaging.so.1
│   ├── libnythera_metadata_core.so.1
│   ├── libnythera_metadata_documents.so.1
│   ├── libnythera_metadata_media.so.1
│   ├── libnythera_metadata_images.so.1
│   ├── libnythera_theme.so.1
│   ├── libnythera_gui.so.1
│   ├── libnythera_widgets.so.1
│   ├── libnythera_filedialogs.so.1
│   └── pkgconfig/
│       ├── nythera-core.pc
│       ├── nythera-config.pc
│       ├── nythera-filesystem.pc
│       ├── nythera-network.pc
│       ├── nythera-discovery.pc
│       ├── nythera-imaging.pc
│       ├── nythera-metadata-core.pc
│       ├── nythera-metadata-documents.pc
│       ├── nythera-metadata-media.pc
│       ├── nythera-metadata-images.pc
│       ├── nythera-theme.pc
│       ├── nythera-gui.pc
│       ├── nythera-widgets.pc
│       └── nythera-filedialogs.pc
├── include/
│   └── nythera-lib/
└── share/
    └── nythera-lib/
        └── assets/
```

The `.so.1` values above illustrate an initial module ABI generation. They do not imply compatibility with the existing aggregate binary.

The existing development prefix and common include root can be retained.

## 7.3 Meson consumption

A future application could declare its dependencies directly.

For example, an Image Viewer might eventually use:

```meson
nythera_dependencies = [
  dependency('nythera-widgets'),
  dependency('nythera-filedialogs'),
  dependency('nythera-imaging'),
  dependency('nythera-metadata-images'),
  dependency('nythera-config'),
]
```

A background service might use:

```meson
nythera_dependencies = [
  dependency('nythera-core'),
  dependency('nythera-config'),
]
```

An application should explicitly declare modules whose public APIs it uses directly. Necessary transitive dependencies should then be resolved automatically.

### Example pkg-config relationship

Illustrative `nythera-widgets.pc`:

```pkgconfig
Name: Nythera Widgets
Description: Native Nythera UI controls and layouts
Version: 0.8.0
Requires: nythera-gui, nythera-theme
Libs: -L${libdir} -lnythera_widgets
Cflags: -I${includedir}/nythera-lib
```

The example version is illustrative, without proposing a particular release bump.

### Public and private dependencies

Meson supports generating pkg-config metadata containing both public and private dependency declarations.

[Meson pkg-config module documentation](https://mesonbuild.com/Pkgconfig-module.html)

I would distinguish them carefully:

| Dependency type | Treatment |
|---|---|
| Required by installed public headers | Public compilation requirements |
| Required by a module's implementation | Private target dependency |
| Required by static consumers | Appropriate private pkg-config requirements |
| Required by the installed shared binary | Runtime package dependency |
| Optional integration | Separate module or adapter |

A dependency being absent from public pkg-config requirements does not mean the runtime library no longer needs it.

Both interfaces must be designed and verified independently.

## 7.4 Selective compilation

Selective linking and installation are part of the design. Compiling a subset from source is a separate option. It would involve resolving external dependencies only for enabled targets. No new build flags or commands are assumed.

## 7.5 Existing development workflow

Keep the existing incremental `build-debug/` workflow, `just build`, authorised `just install debug`, focused tests, `just test` and the accepted-change `just validate-changes` process. The user-local prefix remains `$HOME/.local/opt/nythera-lib`. Build Lib before installation and rebuild both consumers against that installation for the transition.

Both consumer `justfile` implementations currently discover NytheraLib through `nythera-lib.pc`.

- [Shell discovery](../../nythera-shell/justfile#L25-L45)
- [Files discovery](../../nythera-files/justfile#L29-L49)

Those mechanisms would need to become module-aware while continuing to resolve the same configured development prefix.

---

# 8. Arch and AUR package architecture

Binary modularity and package modularity are separate decisions.

## 8.1 One package base, multiple outputs

A single PKGBUILD produces separately installable packages from one AUR package base. The base identifies the source recipe. It does not imply an aggregate runtime package. The existing `nythera-lib-git` base is shown here as an example.

## 8.2 Illustrative package ownership

A module package could own its shared object, linker symlinks, installed public headers and pkg-config file. Exact output names and resource placement remain open.

| Example output | Example dependencies |
|---|---|
| `nythera-lib-core-git` | Common runtime facilities |
| `nythera-lib-widgets-git` | GUI, Theme |
| `nythera-lib-metadata-core-git` | Filesystem, shared scheduler, SQLite, GIO |
| `nythera-lib-metadata-documents-git` | Metadata Core, Poppler, libarchive, libxml2 |
| `nythera-lib-metadata-media-git` | Metadata Core, FFmpeg |
| `nythera-lib-metadata-images-git` | Metadata Core, Exiv2, GdkPixbuf |

## 8.3 Consumer dependencies

Each consumer declares the module packages and SONAMEs it uses. A Files install includes all metadata extractors. An application using only Media Metadata gets Metadata Core without pulling in the Document or Image extractor packages. Other dependencies can still bring individual third-party libraries.

## 8.4 Shared resources

Lib retains shared fonts, Tabler metadata and component translations. A resource package or allocation to the owning modules could provide these files. Application bundles remain with their owners.

## 8.5 Important AUR limitation

Arch's split-package mechanism supports producing multiple installable packages from one PKGBUILD.

It does **not** automatically provide independently compiled source packages.

The official [PKGBUILD documentation](https://man.archlinux.org/man/PKGBUILD.5.en) specifies that dependencies required to build the package collection must be declared globally because `makepkg` does not use individual split-package runtime dependencies to satisfy the initial build requirements.

This has a practical implication:

> A user installing only Nythera Core from the AUR may still need to build the complete NytheraLib package base and install its build dependencies.

They can subsequently install only the required resulting packages, subject to the AUR helper's behaviour.

This distinction matters.

| Benefit | Single split PKGBUILD |
|---|---|
| Only load required shared libraries | Yes |
| Only install required runtime packages | Yes, subject to package selection |
| Avoid unrelated runtime dependencies | Yes |
| Avoid all unrelated source-build dependencies | No |
| Independently rebuild every AUR module | No |
| Maintain one AUR source repository | Yes |

---

# 9. Runtime, memory and compilation implications

## 9.1 Runtime overhead

### Expected benefits

Applications that do not use particular modules can avoid:

- Loading their shared objects.
- Resolving their dependencies.
- Processing associated relocations.
- Running their global constructors, where present.
- Mapping their code and data.

The metadata dependency investigation demonstrates a substantial opportunity here.

### Expected costs

A program consuming most Nythera modules would have additional shared objects to load.

This introduces some additional:

- Dynamic linker work.
- Symbol resolution.
- Relocations.
- Shared-object mappings.
- Cross-library function calls.

Cross-library optimisation may also be more limited than optimisation within one shared-library target.

Files is the application most likely to experience these costs because it will consume most modules.

I would expect the overhead of a sensible number of modules to be manageable, but that must be measured.

## 9.2 Memory usage

One common misconception is that splitting a 90 MB library automatically saves 90 MB of memory.

It does not.

The current debug library contains debugging information, and executable pages are generally loaded on demand. Shared file-backed pages can also be shared between processes.

The meaningful reductions would come from eliminating unnecessary dependency chains and associated private runtime state.

| Measurement | Expected direction |
|---|---|
| Number of mapped libraries in lightweight applications | Lower |
| Private memory associated with omitted libraries | Lower |
| File-backed pages shared between Nythera applications | Still shared |
| Additional loader bookkeeping for full consumers | Slightly higher |
| Total physical memory across the desktop | Requires measurement |

The correct validation should include proportional set size (PSS), private memory, dependency mappings and startup timing.

I would avoid establishing a percentage memory-saving target before representative modular binaries exist.

## 9.3 Installation footprint

The largest potential benefit comes from dependency packages.

An Image Viewer that does not require document or multimedia parsing could avoid those dependency groups.

However, the actual disk savings depend upon what is already installed on the machine.

On a full desktop where FFmpeg and Poppler are installed for other applications, the additional disk saving may be relatively modest.

On a minimal installation or a growing Nythera-focused environment, the difference could be significant.

## 9.4 Compilation

### Incremental builds

The modular architecture can reduce relinking work.

For example:

```text
Change metadata extraction implementation
                  │
                  ▼
       Rebuild Nythera Metadata
                  │
                  ▼
       Update metadata library
```

An ABI-compatible implementation change would not normally require rebuilding GUI, Widgets, Shell or the consuming application executables.

The current shared-library model already provides some of this advantage. The additional benefit is that Lib itself can avoid relinking its entire principal shared library.

### Header changes

The larger benefit will come from correcting the include relationships.

At present, modifications to Shell-oriented configuration types can affect shared controls, rendering types and downstream application code.

Once those dependencies are removed, a Shell widget configuration change should have no reason to trigger compilation of unrelated Files components.

### Clean builds

A full build of all modules may take slightly longer because of:

- Additional link operations.
- Additional generated metadata.
- Visibility and export processing.
- More individual targets.

A selective build should be substantially narrower, provided that Meson dependency discovery is also conditional.

## 9.5 Overall cost assessment

| Area | Expected outcome |
|---|---|
| Lightweight application startup | Potentially substantial improvement |
| Full Files startup | Neutral or small regression possible |
| Lightweight application memory | Potential improvement |
| Full ecosystem memory | Requires measurement |
| Minimal installation footprint | Potentially substantial improvement |
| Incremental Lib builds | Improvement |
| Selective source builds | Improvement |
| Full clean builds | Possible small regression |
| Packaging complexity | Increase |
| ABI management complexity | Increase |
| Application development | Significant improvement |
| Long-term ownership clarity | Significant improvement |

---

# 10. ABI management and versioning

## 10.1 Keep one project version

All modules share NytheraLib’s `VERSION` and Release Please history. The following subset illustrates version alignment.

For example:

```text
NytheraLib 0.8.0

nythera-core         0.8.0
nythera-config       0.8.0
nythera-imaging      0.8.0
nythera-gui          0.8.0
nythera-widgets      0.8.0
nythera-metadata-core       0.8.0
nythera-metadata-documents  0.8.0
nythera-metadata-media      0.8.0
nythera-metadata-images     0.8.0
```

All modules are developed, validated and released together.

This avoids maintaining independent version histories and compatibility matrices for every subsystem.

It also fits the current Release Please architecture.

## 10.2 Independent SONAMEs

Each shared library has its own ABI generation in the approved design.

Illustrative example:

```text
NytheraLib version 0.9.0

libnythera_core.so.1
libnythera_config.so.2
libnythera_imaging.so.1
libnythera_gui.so.1
libnythera_widgets.so.1
```

A breaking Config change could require a Config SONAME change without automatically requiring an unrelated Imaging SONAME change.

This is only safe where the ABI boundary genuinely contains the change.

If one module exposes another module's changed types in public layouts, templates, inheritance or virtual interfaces, the ABI impact can propagate.

That dependency must be reviewed explicitly.

### Version and ABI policy

- One ecosystem source version.
- Per-module ABI generations.
- Explicit module dependency minimums.
- SONAME dependencies in consumer packaging.
- Coordinated releases for incompatible transitions.
- No automatic upper-version limits on application dependencies.

This follows the existing [release compatibility agreements](../../nythera-knowledge-base/shared/release.md#versioning-and-compatibility).

## 10.3 Public and private interfaces

The migration is a useful opportunity to distinguish installed public interfaces from private implementation details.

The current Meson installation exposes a broad selection of headers.

For independently consumable modules, I recommend:

- Documented public headers.
- Private implementation headers excluded from general installation.
- Forward declarations where appropriate.
- Explicit exported symbols.
- Implementation encapsulation for dependency-heavy public classes.
- Avoiding unnecessary exposure of third-party implementation types.
- Clear ownership of process-global state.

Pimpl would be useful for selected services with substantial implementation dependencies, but I would avoid applying it universally to simple UI controls and small value types.

## 10.4 Prevent duplicated shared state

A particularly important migration risk is accidentally compiling common infrastructure into multiple shared libraries.

For example:

```text
Incorrect

GUI      ── contains its own Logger
Widgets  ── contains its own Logger
Network  ── contains its own Logger
```

This could duplicate logging state, registrations, caches, resource roots or other process-global facilities.

The correct arrangement is for one module to own each shared facility, with other modules linking to that owner.

This is also important for:

- C++ RTTI and cross-library casts.
- Render extension registration.
- Global appearance state.
- Shared caches.
- Internationalisation.
- Deferred callbacks.
- Singleton lifetimes.

The existing static checksum engine deserves explicit review here because it currently supports both independent helper consumption and inclusion within Lib.

Its specialised helper path must remain safe, with an unambiguous symbol owner in the graphical process.

---

# 11. Existing release automation

The release architecture remains compatible with modularisation in principle, but several concrete assumptions must change.

## 11.1 Current verified release model

The current Knowledge Base describes:

- Release Please version management.
- `dev` development.
- Approved `testing` snapshots.
- Lightweight AUR metadata generation.
- Lib-first publication.
- Verification before consumer promotion.
- Explicit compatibility coordination.
- Targeted local package checks for relevant changes.

[Current release workflow](../../nythera-knowledge-base/shared/release.md#current-release-entry-point)

The active release participants remain Lib and Files. Shell's release participation is dormant.

The release commands remain unchanged.

```fish
just release lib
just release files
just release lib files
```

A module split does not require introducing separate release commands for every module.

## 11.2 Current automation blockers

### Hardcoded package identities

[plan.py](../packaging/aur/plan.py#L16-L23) currently maps each project to one package name.

The Lib project maps to:

```text
nythera-lib-git
```

That mapping can remain meaningful as a package-base identity, but the tooling must recognise that a package base can produce multiple installable packages.

### Single-package metadata generation

[metadata.py](../packaging/aur/metadata.py#L250-L297) currently reads one `pkgname` and emits one package record.

A split PKGBUILD contains multiple package names and package-specific dependency declarations.

The existing metadata generation therefore cannot correctly represent the proposed package architecture unchanged.

### Hardcoded dependency validation

[metadata.py](../packaging/aur/metadata.py#L349-L362) currently expects:

```text
nythera-lib
libnythera_lib.so
nythera-lib-git>=...
```

A modular Files package will require several different module dependencies and SONAME declarations.

### Existing consumer declarations

Files currently declares:

- [Meson dependency of at least 0.7.0](../../nythera-files/meson.build#L81-L84)
- [Aggregate AUR package and SONAME dependency](../../nythera-files/packaging/aur/PKGBUILD#L10)

Shell declares:

- [Meson dependency of at least 0.1.0](../../nythera-shell/meson.build#L108-L109)
- [Aggregate AUR package and SONAME dependency](../../nythera-shell/packaging/aur/PKGBUILD#L10)

Both application build declarations would need to migrate, independently of their publication status.

## 11.3 Release automation changes in scope

Keep Lib as one release project. Adapt the existing package-base lookup, PKGBUILD handling, `.SRCINFO` generation and validation to represent each output's own dependencies, providers and SONAMEs. Replace aggregate dependency checks with per-module checks. The choice of metadata generator remains open.

Preserve Release Please, the existing `VERSION-pkgrel` and retry rules, lightweight metadata checks and the targeted local package check for dependency, file ownership and ABI changes. Keep the existing revision and [coordinated successor mechanism](../../nythera-knowledge-base/shared/release.md#versioning-and-compatibility) for Files. Shell stays outside AUR eligibility, validation and publication.

---

# 12. Coordinated migration plan

The steps describe engineering order within **one transition**. They are not separate releases. Lib, Shell and Files move together without shipping an intermediate aggregate, a compatibility library or a transitional metapackage.

## 12.1 Map build ownership

Use the existing source groups to separate module targets, public headers, internal dependencies and external requirements. Replace the [aggregate test dependency](../meson.build#L1176-L1179) where it would mask missing module dependencies. Keep shared state in its owning module and preserve the checksum path for the Files helpers.

## 12.2 Establish the foundation and correct application ownership

- Separate generic scheduling and polling from graphical event handling. Let applications supply their ID, name, paths, private assets, window identity and lock scope. Keep shared assets independent and make font error handling independent of bundle selection.
- Keep [argument parsing](../src/cli/parse.h) and generic help/completion mechanics in Lib. Move [Shell command definitions](../src/cli/schema_root.h), executable assumptions and [plugin completion providers](../src/cli/completions.cpp#L215-L239) into Shell.
- Separate Config mechanics from Shell's configuration model, defaults, serialization, output resolution and migrations. Keep Files validation and policy in Files. Preserve storage paths, shared theme inheritance, standalone fallback and existing persistence semantics.

## 12.3 Separate services and all four metadata modules

Establish Filesystem, Network, Discovery and CPU-side Imaging. Split Metadata Core, Document, Media and Image in this step, including capability reporting and dependency ownership. Keep metadata processing independent of GPU upload. Files selects all extractors. Shell omits them.

## 12.4 Separate presentation and complete the public API

Build Theme, GUI, Widgets and File Dialogs around resolved appearance, accessibility, colour and shadow values. Remove full Shell settings from reusable controls. Move Shell theme actions and IPC out of the shared interface as described in §4.7. Break the general icon/file artwork dependency cycle and preserve both thumbnail cache policies.

## 12.5 Switch both applications and package outputs together

Update both consumers' Meson, pkg-config discovery and package declarations to select modules. Update split packaging and the existing automation alongside them. Build Lib, install into the authorised development prefix and rebuild both applications against the same modular installation. Check that their direct and transitive link requirements are satisfied without the old aggregate. Keep normal maintainer acceptance and restart procedures.

## 12.6 Apply the existing release sequence when authorised

Development stays on `dev`, with application `main` untouched and `testing` reserved for authorised publication. Coordinate the breaking Lib change with the reviewed Files successor. The existing orchestrator publishes and verifies Lib before promoting Files. The local transition uses matching applications and libraries together. Publication order does not imply that an old application binary can run with the modular installation. **Shell participates in the source and binary transition only. Shell AUR publication remains disabled.**

---

# 13. Outstanding implementation details

The module boundaries, four-way metadata split, package model, versioning and direct transition are settled. Implementation choices still include exact target and package spellings, source layout, private header placement, initial ABI numbers, extractor binding, asset placement, per-target dependency lists and split metadata generation. The application examples and performance estimates do not set requirements for future applications.

---

# 14. Validation considerations for implementation

These examples guide focused checks under the existing workflow. They add no new release gates.

| Question | Useful evidence |
|---|---|
| Can another application use Lib independently? | An installed-header consumer supplies its own identity and paths and links the public Theme interface without Shell symbols. |
| Are the module boundaries effective? | Compare pkg-config and ELF dependencies for headless Core/Config, individual metadata extractors and a window using Widgets. Check capability results for the selected extractors. |
| Do both applications retain their behaviour? | Exercise Files standalone and inherited appearance, metadata and helpers, along with Shell settings, CLI, themes and rendering. Visual acceptance remains with the maintainer. |
| Can the package set replace the aggregate? | Inspect split file ownership, dependency resolution, SONAME providers and the coordinated application upgrade using the existing local package check. |
| What savings were realised? | Compare like-for-like dependency counts, installation size, startup time, PSS and builds against the baseline. Section 2 estimates reachability only. |

---

# 15. Investigation scope and limitations

The investigation covered the current source trees and existing development binaries.

| Repository | Inspected HEAD |
|---|---|
| NytheraLib | `d22622e` |
| Nythera Shell | `5952ffc6b` |
| Nythera Files | `d86c1be` |
| Nythera Knowledge Base | `412ac7b` |

The [original architectural audit](NYTHERA-ARCHITECTURE-AUDIT.md) documents the ownership and public API findings. The baseline reflects the inspected source trees and existing development binaries. The dependency reductions are modelled estimates. The 14 December decision updates the design and plan only. No modular implementation, build, deployment or release is claimed.
