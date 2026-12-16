# NytheraLib architectural audit

## Executive assessment

**NytheraLib is fundamentally heading in the right direction, but it has not yet completed its transition from shared Shell infrastructure into a genuinely application-agnostic framework.**

The foundations are strong. Rendering, UI components, filesystem services, configuration infrastructure, shared assets and platform integration provide a substantial starting point for future Nythera applications.

The most significant architectural weakness is that **NytheraLib still understands too much about the applications consuming it**, particularly Nythera Shell.

There are also genuine dependency-footprint and public-interface concerns. None currently justify dismantling the library or undertaking a wholesale architectural rewrite.

| Area | Assessment | Principal finding |
|---|---|---|
| Application independence | 🟠 Needs improvement | Shell-specific behaviour and application identities remain embedded in Lib. |
| Modularity | 🟡 Generally good | Recognisable subsystems with some significant cross-boundary coupling. |
| Reusability | 🟢 Strong | Extensive reusable functionality, particularly UI and rendering. |
| Dependency footprint | 🟠 Needs improvement | Lightweight consumers inherit substantial unrelated runtime dependencies. |
| Ownership boundaries | 🟠 Needs improvement | Application configuration, CLI definitions and policy remain in Lib. |
| Extensibility | 🟡 Promising | Good extension mechanisms already exist, but several interfaces assume a two-application ecosystem. |

**My overall recommendation is targeted architectural refinement, preserving the existing shared-library model.**

---

## 1. Architectural baseline

The Knowledge Base establishes a clear division of responsibility.

| Project | Responsibility |
|---|---|
| NytheraLib | Reusable infrastructure, rendering, controls, common services and assets. |
| Nythera Shell | Desktop behaviour, compositor integration, panels, widgets and desktop services. |
| Nythera Files | File management workflows, browsing, application settings and privilege policy. |

The established architecture explicitly requires application-specific identifiers, configuration namespaces, persistence policies, UI semantics and workflows to remain with their respective applications.

References:

- [Ecosystem architecture](../../nythera-knowledge-base/shared/ecosystem.md)
- [NytheraLib architecture](../../nythera-knowledge-base/lib/architecture.md#shared-ownership)
- [Library architectural decisions](../../nythera-knowledge-base/lib/decisions.md#independent-shared-infrastructure)
- [Configuration and shared-library contracts](../../nythera-knowledge-base/shared/storage.md#agreed-ecosystem-storage-finalised-2026-12-04)

I have assessed Lib against those agreements and your longer-term vision, using the current implementation and both existing consumers as evidence.

The central architectural question is whether developing a hypothetical **Nythera Notes** application would primarily involve implementing note-taking functionality.

Today, the answer is *mostly*, with several important qualifications.

---

# 2. Existing architectural strengths

## 2.1 The library already provides a substantial application foundation

A new application can draw upon:

- Wayland connection management and surfaces.
- Rendering, scene graphs, shaders and animations.
- Text rendering, fonts and glyphs.
- Layout, controls, dialogs, popups and tooltips.
- Keyboard, pointer, clipboard and drag-and-drop infrastructure.
- Theme generation and colour management.
- Internationalisation.
- Logging and crash diagnostics.
- Configuration parsing, monitoring and persistence.
- Filesystem operations, metadata, thumbnails and directory scanning.
- Networking, scheduling and utility services.

This is precisely the kind of shared foundation your vision describes.

The division into directories such as [render](../src/render), [ui](../src/ui), [wayland](../src/wayland), [theme](../src/theme), [config](../src/config) and [core](../src/core) is generally meaningful. These represent identifiable areas of responsibility.

I would preserve this organisation.

## 2.2 The rendering extension mechanism is particularly good

One of the strongest examples of the intended architecture is `RenderExtension`.

[RenderBackend::extension()](../src/render/backend/render_backend.h#L244-L260) allows consumers to provide their own rendering extensions while Lib manages their lifecycle.

This is already being used successfully by both applications:

| Application | Application-owned rendering |
|---|---|
| Shell | [Weather effect program](../../nythera-shell/src/shell/render/weather_effect_node.cpp#L74) |
| Files | [Address bar segment program](../../nythera-files/src/filemanager/navigation/address_bar_segments.cpp#L116) |

Lib provides the rendering infrastructure. Each application supplies its distinctive visual behaviour.

This is an excellent model for future development because an application can introduce specialised rendering without requiring a new feature in Lib's central rendering interface.

The [Wayland extension mechanism](../../nythera-shell/src/shell/wayland/layer_surface.cpp#L78-L79) follows a similarly useful pattern.

## 2.3 UI components support application-owned behaviour

The virtualised controls demonstrate good separation.

For example, [VirtualGridAdapter](../src/ui/controls/virtual_grid_view.h#L29-L121) delegates responsibilities including:

- Creating tiles.
- Binding application data.
- Handling activation.
- Handling selection and pointer interaction.
- Supplying tooltips and overlays.

The grid infrastructure does not need to understand whether it is displaying files, applications, photographs or documents.

A future Nythera application could build on this functionality without adopting Files' data model.

This is the kind of abstraction Lib should continue favouring.

## 2.4 Shared assets and translations are correctly centralised

Shared fonts, Tabler glyphs and common component translations have a clear owner.

The internationalisation service supports explicitly supplied shared and application-specific translation directories, allowing application translations to supplement or override shared content.

References:

- [i18n_service.h](../src/i18n/i18n_service.h#L79-L89)
- [i18n_service.cpp](../src/i18n/i18n_service.cpp#L87-L126)
- [Shared asset installation](../meson.build#L693-L701)

This is a sound arrangement. The application-specific asset selection mechanism does need improvement, which I cover below.

## 2.5 Configuration mechanics are increasingly reusable

Several parts of the configuration infrastructure already provide suitable general-purpose abstractions:

- [TOML persistence](../src/config/toml_persistence.h)
- [Configuration monitoring](../src/config/config_monitor.h#L85-L146)
- [Declarative schema validation](../src/config/schema/declarative_schema.cpp)
- [Configuration merging](../src/config/config_merge.h)
- [State storage](../src/config/state_store.h)

Files demonstrates the value of this separation by constructing its own validator, supplying its own application identity and adding shortcut validation.

[Files configuration implementation](../../nythera-files/src/filemanager/config/file_manager_settings.cpp#L189-L240)

The underlying mechanisms are reusable. The main weakness is the higher-level configuration service built on top of them.

---

# 3. Genuine architectural problems

## 3.1 Configuration remains heavily Shell-specific

**Priority: High**

This is the most substantial ownership and coupling problem I found.

NytheraLib's configuration subsystem contains a considerable portion of Shell's application model.

[config_types.h](../src/config/config_types.h) defines, among other things:

| Configuration | Source |
|---|---|
| Bars and monitor overrides | [BarConfig](../src/config/config_types.h#L215) |
| Shell session behaviour | [ShellSessionConfig](../src/config/config_types.h#L389) |
| Desktop widgets | [DesktopWidgetsConfig](../src/config/config_types.h#L998) |
| Lock screen configuration | [LockscreenConfig](../src/config/config_types.h#L752) |
| Dock configuration | [DockConfig](../src/config/config_types.h#L914) |
| On-screen displays | [OsdConfig](../src/config/config_types.h#L1037) |
| Notification configuration | [NotificationConfig](../src/config/config_types.h#L1057) |

These are accompanied by application-specific behaviour.

For example:

- [ConfigService::resolveActiveConfigLocation()](../src/config/config_service.cpp#L389-L394) explicitly selects Shell's configuration directory.
- [ConfigService::loadAll()](../src/config/config_service.cpp#L1382-L1394) seeds built-in widgets and loads Shell's system configuration.
- [ConfigService::resolveForOutput()](../src/config/config_service.cpp#L774) implements bar configuration resolution.
- [Configuration migrations](../src/config/config_migrations.cpp#L1571-L1690) handle lockscreen settings, workspace behaviour, keyboard layout widgets, dock settings and plugin updates.

These responsibilities go beyond providing shared configuration infrastructure.

### Why this matters

A change to the way Shell represents its dock, widgets or session behaviour can require modifying NytheraLib.

Where those changes affect public types or class layouts, they can also require rebuilding unrelated consumers under the established ABI rules.

That is a demonstrated architectural dependency, even though it does not mean every Shell configuration change requires rebuilding Files.

### The coupling reaches shared UI

This is where the problem becomes particularly relevant to future applications.

Shared controls and dialogs consume Shell configuration types directly.

Examples include:

- [ContextMenuPopup](../src/ui/controls/context_menu_popup.h#L83)
- [SelectDropdownPopup](../src/ui/controls/select_dropdown_popup.h#L32)
- [Popup chrome](../src/ui/popup_chrome.h#L51)
- [Surface shadows](../src/shell/surface/shadow.h#L25-L36)
- [DialogPopupHost](../src/ui/dialogs/dialog_popup_host.cpp#L32-L33)

`DialogPopupHost`, for example, obtains shadow settings through `config().shell.shadow` and UI scale through the configuration service.

Files also maintains an inheritance-only Shell configuration service.

[Files application configuration](../../nythera-files/src/filemanager/app/file_manager.h#L276)

The established theme inheritance behaviour is legitimate. The architectural concern is how much Shell-specific infrastructure must accompany that inheritance.

### Recommendation

Gradually separate three responsibilities.

| Responsibility | Recommended owner |
|---|---|
| TOML, merging, validation, monitoring, persistence and state infrastructure | Lib |
| Shared appearance, accessibility and styling contracts | Lib |
| Bars, docks, widgets, lockscreen, session configuration and migrations | Shell |

Shared controls should be able to consume resolved appearance settings independently of Shell's complete configuration model.

This would also allow future applications to inherit the Nythera appearance without adopting Shell's internal configuration representation.

---

## 3.2 Application identity is hardcoded in multiple subsystems

**Priority: High for future application development**

Several public facilities assume that the Nythera ecosystem consists of exactly two applications.

### Application paths

[application_paths.h](../src/config/application_paths.h#L9-L17) defines:

```cpp
enum class Application { Shell, Files };
```

The directory resolution then selects either `/shell` or `/files`.

A third application cannot use these helpers for its own configuration, cache, state and data directories without modifying Lib or implementing its own equivalent functionality.

The shared directory conventions are appropriate. The closed application list is the limitation.

### Application assets

[resource_paths.cpp](../src/core/files/resource_paths.cpp#L224) selects either the Shell or Files asset resolver.

[selectFilesAssets()](../src/core/files/resource_paths.cpp#L322-L329) changes a process-global flag, while the resulting asset root is cached.

Files explicitly selects its bundle during [startup](../../nythera-files/src/filemanager/app/main.cpp#L36).

A third application has no equivalent general registration mechanism.

More significantly, application identity affects rendering behaviour.

[RenderContext::initialize()](../src/render/render_context.cpp#L124-L132) passes:

```cpp
!paths::usingFilesAssets()
```

as the requirement for loading the shared icon font.

[CairoGlyphRenderer](../src/render/text/cairo_glyph_renderer.cpp#L191-L197) then either throws an exception or logs a warning depending on that value.

This is a concrete example of application-specific policy crossing subsystem boundaries. Asset selection is indirectly determining renderer error handling.

### Window identity

The general-purpose Wayland toplevel defaults to Shell's application ID.

- [Toplevel configuration](../src/wayland/toplevel_surface.h#L41)
- [Toplevel implementation](../src/wayland/toplevel_surface.cpp#L91)

Files correctly supplies its own identity explicitly, but a new consumer relying on the default would identify itself as Shell.

### Internal application metadata

[internal_app_metadata.cpp](../src/system/internal_app_metadata.cpp#L11-L18) contains a hardcoded Shell application definition, including the settings window title and icon.

This is subsequently consulted by shared [application identity resolution](../src/system/app_identity.cpp#L267-L275).

### Single-instance locking

[SingleInstanceLock](../src/app/single_instance_lock.cpp#L115) constructs a lock using the fixed `nythera-<display>.lock` naming convention.

The [public interface](../src/app/single_instance_lock.h#L16-L44) offers no application identifier or explicit lock destination.

A future application adopting this helper unchanged could contend with Shell's lock.

That collision is a predictable consequence of the implementation. I found no evidence of an existing collision between Shell and Files.

### Recommendation

Introduce a small, application-supplied identity and resource description encompassing:

- Application ID.
- Application directory name.
- Display name.
- Application asset location.
- Runtime namespace where applicable.

Keep behaviour such as mandatory font availability independently configurable.

The desired outcome is that adding Nythera Notes, Nythera Music or another application does not require extending an application enumeration or adding another boolean to NytheraLib.

---

## 3.3 The public ThemeService contract is incomplete

**Priority: High**

This is a particularly concrete integration problem.

The installed [ThemeService header](../src/theme/theme_service.h#L26-L66) publicly declares methods including:

```cpp
void toggleLightDark();
void cycleMode();
void registerIpc(IpcService& ipc);
```

It also declares `saveWallpaperPaletteAsCustom()`.

Their implementations reside in Shell:

- [theme_service_shell.cpp](../../nythera-shell/src/theme/theme_service_shell.cpp#L12-L37)
- [theme_service_ipc.cpp](../../nythera-shell/src/theme/theme_service_ipc.cpp#L71)
- [Shell build declarations](../../nythera-shell/meson.build#L324-L325)

I checked the dynamic symbol table of the existing NytheraLib debug binary. It exports `ThemeService::apply()`, but does not export those four methods.

### Practical implication

A new application can include the installed public header and compile a call to one of these methods, only to encounter an unresolved symbol when linking against NytheraLib alone.

This is a genuine mismatch between the public API and the functionality provided by the library.

It does not establish that Files is currently broken. Files can avoid those methods.

### Recommendation

Keep the shared palette generation, theme resolution, colour management and transition functionality in Lib.

Move Shell's IPC registration and application-specific theme actions behind a Shell-owned controller or adapter.

Lib's installed public interface should be complete for an independent consumer.

I would address this early because it is relatively well contained and directly improves the reliability of Lib as an application development platform.

---

## 3.4 Shell's CLI is owned by Lib

**Priority: Medium–high**

There is a useful generic CLI foundation in Lib.

For example, [parseArgs()](../src/cli/parse.h) operates on a supplied command definition.

However, the library also contains and installs:

- [Shell's root command schema](../src/cli/schema_root.h)
- [Plugin commands](../src/cli/schema_plugins.h)
- [Dmenu commands](../src/cli/schema_dmenu.h)
- [Firefox theme commands](../src/cli/schema_firefox_theme.h)
- [Shell IPC commands](../src/cli/schema_msg.h)

The completion generator directly embeds commands such as `nythera msg plugins list`, along with the executable name and Shell-specific completion providers.

[completions.cpp](../src/cli/completions.cpp#L215-L239)

These are compiled into Lib and exposed through its installed headers.

[Meson CLI installation](../meson.build#L715-L726)

### Practical implication

Adding or changing a Shell command can require modifying a shared infrastructure library.

Meanwhile, a new Nythera application cannot use the complete CLI generation functionality for its own executable without adapting the implementation.

### Recommendation

| Keep in Lib | Move to Shell |
|---|---|
| Argument parsing | Shell command definitions |
| Command schema primitives | Shell IPC commands |
| General help formatting | Plugin completion providers |
| Parameterised completion generation | Shell-specific executable and command behaviour |

This is a relatively clear ownership correction.

---

## 3.5 Files-specific configuration policy remains in Lib

**Priority: Medium**

[files_config_validator.cpp](../src/config/files_config_validator.cpp#L7-L14) constructs a validator with a fixed Files application ID, display name and schema requirement.

Files already constructs an application-owned validator using the same reusable infrastructure, with additional validation for its shortcut configuration.

[Files validator](../../nythera-files/src/filemanager/config/file_manager_settings.cpp#L189-L201)

I found no direct production call to `validateFilesConfiguration()` in the inspected Lib, Shell or Files source trees.

This suggests a remaining application-specific wrapper that may no longer need to be part of Lib's public contract.

Its usage outside the inspected repositories and compatibility obligations would need checking before retirement.

This is a smaller issue than Shell's configuration ownership, but it illustrates the same architectural principle.

---

# 4. Dependency footprint

## 4.1 The current dependency footprint is genuinely broad

NytheraLib currently combines desktop rendering, image processing, document metadata extraction, networking, configuration and other services into its principal shared library.

I inspected the existing `build-debug/libnythera_lib.so` using `readelf`.

**The binary declares 40 direct ELF `DT_NEEDED` entries**, including language and system runtime libraries.

The following are representative.

| Subsystem | Dependencies |
|---|---|
| Rendering | EGL, GLESv2, Wayland EGL |
| Desktop integration | Wayland client, xkbcommon |
| Typography | Cairo, Pango, HarfBuzz, Fontconfig, FreeType |
| Image processing | WebP, JPEG XL, GdkPixbuf, librsvg |
| Media metadata | FFmpeg libraries |
| Document handling | Poppler, libarchive, libxml2 |
| Image metadata | Exiv2 |
| Storage | SQLite |
| Networking | libcurl |
| Configuration | toml++ |
| Markdown | md4c |
| Checksums | BLAKE3, xxHash |

References:

- [Meson dependency declarations](../meson.build#L96-L154)
- [Metadata dependencies](../meson.build#L516-L519)
- [Shared-library target](../meson.build#L608-L617)
- [Arch package dependencies](../packaging/arch/PKGBUILD#L9-L12)

### What this means in practice

A lightweight Nythera application using the main library for a window, text input and ordinary controls will also require the runtime libraries associated with PDF processing, media metadata and archive handling.

That is a demonstrated dependency cost.

The dynamic loader must resolve the shared object's required dependencies even when the application never requests those features.

However, this does **not** establish that:

- Every subsystem initialises at startup.
- Every shared-library page becomes resident.
- Every dependency substantially increases memory usage.
- Nythera applications are currently experiencing unacceptable startup performance.

Those claims would require runtime measurement.

## 4.2 Public build dependencies and runtime dependencies are distinct

The generated `nythera-lib.pc` publicly requires Wayland, EGL, GLES, Cairo, Pango, xkbcommon, GIO, libcurl, nlohmann JSON and toml++.

[Public pkg-config requirements](../meson.build#L679-L690)

This is narrower than the complete runtime dependency graph, which is a positive aspect of the current arrangement.

Some of these dependencies are legitimately exposed through public headers, such as [HttpClient](../src/net/http_client.h#L5).

There is still an opportunity to review whether every dependency needs to be propagated to every consumer through the main pkg-config module.

Reducing pkg-config requirements alone would not remove the corresponding runtime dependencies.

## 4.3 There is already a successful precedent for narrower consumption

The checksum engine is built as a separate static library and exposed through `nythera-checksum`.

[Checksum build definition](../meson.build#L585-L605)\
[Checksum pkg-config module](../meson.build#L670-L677)

Files uses this for its operation engine and administration helper.

[Files helper dependencies](../../nythera-files/meson.build#L255-L259)

This allows specialised consumers to use checksum functionality without loading the entire desktop library.

That is an important architectural precedent. It demonstrates that focused consumption can be supported without abandoning NytheraLib as a cohesive project.

### Recommendation

I would investigate dependency separation in this order.

| Candidate | Justification |
|---|---|
| Metadata extraction | Concentrates substantial document, archive, image and multimedia dependencies. |
| Specialised image and thumbnail codecs | Potentially useful for consumers requiring fewer formats. |
| Headless infrastructure | Useful if future CLI utilities or background services need Lib without a graphics stack. |

Metadata extraction is the strongest initial candidate for investigation.

Possible solutions include optional implementation modules, separately consumable targets or selectively loaded backends.

I would establish actual application requirements and measure the benefit before choosing one.

**I would not recommend splitting every subsystem into its own shared library.** The additional packaging, compatibility, release and dependency-management overhead would need a much stronger justification.

---

# 5. Modularity and internal coupling

## 5.1 The principal modularity problem is dependency direction

Several shared subsystems depend on higher-level configuration or UI definitions.

For example:

| Component | Dependency |
|---|---|
| [Configuration types](../src/config/config_types.h#L9) | UI styling |
| [Configuration colour specifications](../src/config/color_spec.h#L3) | UI palette |
| [Popup chrome](../src/ui/popup_chrome.h#L3) | Complete configuration types |
| [Wallpaper rendering](../src/render/programs/wallpaper_program.h#L3) | Configuration types |
| [Scene input areas](../src/render/scene/input_area.h#L4) | UI tooltip content |
| [Wayland text input](../src/wayland/text_input_service.h#L3) | UI text-input interface |

These are cross-subsystem dependencies, including dependencies in both directions between configuration and UI.

They are not necessarily circular C++ includes, and some are entirely reasonable.

For example, a small text-input interface shared between Wayland and UI can be an effective abstraction.

The more concerning dependencies are those where a generally reusable subsystem requires an application-specific or exceptionally broad configuration model.

### Recommended direction

```text
                 Nythera applications
                          │
             Application-specific policy
                          │
        ┌─────────────────┴─────────────────┐
        │                                   │
  Shared UI and dialogs             Shared services
        │                                   │
  Rendering and input              Config mechanisms
        │                                   │
        └─────────────────┬─────────────────┘
                          │
              Shared types and utilities
```

This is a conceptual dependency direction. It does not require physically reorganising every directory.

Small shared value types such as shadow settings, appearance preferences and rendering parameters should be usable independently of a complete application configuration model.

## 5.2 Rendering has some specialised responsibilities

The public [RenderBackend](../src/render/backend/render_backend.h#L181-L230) includes dedicated operations for:

- Screen frames.
- Audio visualisation.
- Wallpapers.
- Wallpaper masks.
- Lock screen transitions.

These capabilities can be useful shared rendering primitives.

The concern is that each specialised operation added to the central virtual interface increases the responsibilities of every backend implementation, with potential ABI consequences.

The existing implementation already mitigates some runtime concerns by initialising specialised shader programs on demand.

[GLES rendering implementation](../src/render/backend/gles_render_backend.cpp#L840-L852)

### Recommendation

Use the existing rendering extension mechanism preferentially for future application-specific effects.

Retain established shared rendering primitives where they provide a cohesive, useful abstraction.

I would not move all existing wallpaper or lockscreen rendering code solely because Shell is currently its primary consumer.

---

# 6. Ownership decisions that should be preserved

A directory name, application-specific origin or single current consumer is insufficient evidence that functionality belongs outside Lib.

Several areas deserve explicit protection from unnecessary extraction.

| Functionality | Recommendation | Reason |
|---|---|---|
| File dialogs | Keep | General application functionality. |
| Directory scanning | Keep | Useful to file pickers and other applications. |
| File metadata and thumbnails | Keep ownership in Lib | Explicitly established shared responsibility. Dependency isolation is a separate decision. |
| File columns | Keep shared definitions | Used by Lib's own [file entry rows](../src/ui/dialogs/file_entry_row.h#L4) and Files. |
| Directory metadata | Keep | Used by Lib's own [file icon component](../src/ui/dialogs/file_icon.h#L3). |
| Shadow geometry | Keep | Shared [popup chrome](../src/ui/popup_chrome.cpp#L48-L49) already consumes it. Decouple its configuration type. |
| Audio visualisation | Keep where reusable | A potential Nythera music application could consume it directly. |
| Calendar controls | Keep | Useful across a range of applications. |
| Wallpaper processing | Keep reusable mechanisms | Image transitions, palette generation and rendering have wider potential. |
| Theme generation | Keep | Central to consistent Nythera application styling. |

In particular, moving everything under `src/filemanager/` into Files or everything under `src/shell/` into Shell would be an overly simplistic response.

Some code in these areas is already serving shared components correctly.

The relevant distinction is between **providing a capability** and **deciding how a particular application behaves**.

---

# 7. Extensibility: the third-application test

Consider building a hypothetical Nythera Notes application today.

| Requirement | Current experience |
|---|---|
| Create a Wayland window | Readily reusable, with explicit application ID. |
| Render text and icons | Readily reusable. |
| Construct toolbars, menus and settings | Readily reusable. |
| Provide file-open and save dialogs | Readily reusable. |
| Provide virtualised document lists | Readily reusable. |
| Supply application translations | Supported through explicit translation directories. |
| Provide custom rendering | Supported through rendering extensions. |
| Store application configuration | Reusable underlying mechanics, restricted application path helpers. |
| Register application assets | Existing resolver assumes Shell or Files. |
| Inherit Nythera styling | Possible, with Shell-oriented configuration coupling. |
| Enforce single-instance behaviour | Existing helper requires generalisation or replacement. |
| Generate application CLI completions | Existing implementation assumes Shell. |
| Avoid media and PDF dependencies | Not possible through the principal shared library alone. |

This illustrates both how far NytheraLib has progressed and where future application development would encounter friction.

The foundation is sufficiently mature to build another application. The objective should be to ensure its development does not require repeatedly teaching Lib about the new application.

---

# 8. Recommended architectural direction

I would retain a single NytheraLib repository, a cohesive development workflow and the principal shared library.

Within that structure, I would establish clearer logical boundaries.

```text
NytheraLib
│
├── Foundation
│   ├── Logging and diagnostics
│   ├── Utilities and scheduling
│   ├── Application identity and paths
│   └── Configuration mechanics
│
├── Platform
│   ├── Wayland
│   ├── Input
│   ├── Desktop integration
│   └── System services
│
├── Presentation
│   ├── Rendering and scene graph
│   ├── Themes and styling
│   ├── Controls and layouts
│   └── Dialogs and popups
│
├── Services
│   ├── Filesystem infrastructure
│   ├── Metadata and thumbnails
│   ├── Networking
│   └── Other reusable capabilities
│
└── Shared resources
    ├── Fonts
    ├── Glyphs
    └── Translations
```

These are logical ownership boundaries. They do not require five separate binaries, repositories or even an immediate directory restructure.

Above them, each application would own its configuration model, workflows, UI composition, application identity, specialised behaviour and integration policies.

---

# 9. Recommended priorities

## Priority 1 — Correct concrete public API and independence problems

These changes provide immediate architectural value.

1. Resolve the incomplete `ThemeService` public interface.
2. Generalise application paths and asset registration.
3. Make single-instance locking application-scoped.
4. Remove Shell-specific default window identity from general-purpose infrastructure.
5. Separate icon-font error handling from application asset selection.

## Priority 2 — Reduce configuration coupling

This is the most important longer-term improvement.

1. Establish small shared appearance and styling contracts.
2. Allow shared UI components to consume those contracts independently.
3. Separate Shell configuration models and migrations from general configuration infrastructure.
4. Preserve existing shared theme inheritance and standalone Files behaviour.
5. Review and retire redundant application-specific configuration wrappers where compatible.

This should be staged carefully because of the number of existing consumers and the public ABI involved.

## Priority 3 — Correct remaining ownership boundaries

1. Move Shell's command definitions and completion providers to Shell.
2. Generalise reusable CLI generation.
3. Allow application-owned metadata registration.
4. Prefer existing extension mechanisms for new specialised rendering.

## Priority 4 — Evaluate dependency isolation

1. Measure the dependency footprint of representative lightweight consumers.
2. Identify which dependency groups provide worthwhile isolation.
3. Investigate metadata extraction first.
4. Introduce additional consumption targets only where justified.

This priority is partly dependent on the next applications you intend to develop. A lightweight CLI utility and a multimedia application would have very different requirements.

---

# 10. Optional safeguards for continued growth

These are improvements worth considering once the primary ownership problems are addressed.

### An independent consumer test

A small application fixture built exclusively against the installed NytheraLib headers and pkg-config module could verify:

- Independent application identity.
- Configuration and resource discovery.
- Shared UI construction.
- Public API linking.
- Custom rendering extensions.
- Absence of Shell and Files implementation requirements.

This would detect problems such as the current `ThemeService` contract much earlier.

### Lightweight dependency-boundary checks

Targeted checks could identify newly introduced:

- Hardcoded application IDs.
- Application-specific configuration dependencies in shared UI.
- Shell command definitions.
- Dependencies on application-owned headers.

These should focus on agreed architectural invariants and allow intentional exceptions.

### Public API discipline

As the ecosystem grows, distinguishing supported consumer interfaces from implementation details will become increasingly valuable.

The library currently installs a broad range of headers, including specialised components and implementation-facing structures.

Reducing unnecessary exposure over time would help limit downstream rebuild requirements and preserve implementation flexibility.

### Updated architectural documentation

There is also some documentation drift.

The Knowledge Base and Lib README describe SONAME `.so.0`, while the current [Meson definition](../meson.build#L614-L616) and inspected binary use `.so.1`.

The Knowledge Base lists Files' minimum library version as `0.1.1`, while its [current build declaration](../../nythera-files/meson.build#L81-L82) requires `0.7.0`.

These are documentation discrepancies rather than architectural defects, but they matter when planning coordinated changes.

---

# 11. Audit scope and verification

The audit examined the current working trees against these Git revisions.

| Repository | HEAD |
|---|---|
| NytheraLib | `d22622e` |
| Nythera Shell | `5952ffc6b` |
| Nythera Files | `d86c1be` |
| Nythera Knowledge Base | `412ac7b` |

I inspected source implementations, public headers, Meson declarations, consumer usage, packaging, generated pkg-config metadata and the existing debug library's ELF dependencies and exported symbols.

Two parallel Luna investigations covered ownership and application reuse. I independently checked their findings against the actual dependency relationships, including identifying cases where apparently application-specific helpers are already consumed internally by Lib.

This was a read-only audit. I did not build, install, launch, restart, edit or commit anything. Concurrent working-tree changes appeared during the audit and were left untouched.

Runtime performance and memory consumption were not benchmarked. Dependency findings establish linkage and installation requirements, without asserting measured performance regressions.

---

# Final verdict

**NytheraLib is already a credible foundation for a family of Nythera applications.**

Its strongest characteristics are the breadth of reusable functionality, composable controls, rendering extensions, shared visual infrastructure and increasingly general configuration mechanisms.

Its greatest architectural debt comes from application responsibilities that survived the original extraction from Shell.

The library's long-term health will depend on maintaining one central principle:

> NytheraLib should provide the capabilities required to build a Nythera application. Each application should decide how those capabilities are used.

I would prioritise application independence, configuration boundaries and complete public interfaces before undertaking any major dependency restructuring.

There is no compelling architectural reason to replace the existing shared-library model. The most valuable work is making it possible to develop the third, fourth and fifth Nythera applications without repeatedly modifying Lib to accommodate their identities and application-specific behaviour.
