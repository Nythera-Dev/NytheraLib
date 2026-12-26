project('nythera-lib', ['c', 'cpp'],
  version: files('VERSION'),
  meson_version: '>=1.11',
  default_options: [
    'cpp_std=c++23',
    'cpp_extensions=false',
    'warning_level=0',   # applied selectively to our target; avoids noise in vendored code
    'b_ndebug=if-release',
    'pkgconfig.relocatable=true',
  ],
)

cc  = meson.get_compiler('c')
cpp = meson.get_compiler('cpp')


# Clang with libc++ requires an opt-in flag to use experimental C++ libraries.
# The supported Clang configuration uses libstdc++, which exposes them directly.
is_libcxx = cpp.get_define('_LIBCPP_VERSION', prefix: '#include <version>' ) != ''
if is_libcxx
  add_project_arguments('-fexperimental-library', language: 'cpp')
  add_project_link_arguments('-lc++experimental', language: 'cpp')
endif

# Sanitizers are enabled via meson's built-in -Db_sanitize=address,undefined.
# lsan_suppressions.cpp is only needed when address sanitizer is active.
sanitize = get_option('b_sanitize') != 'none'

tests_opt = get_option('tests')
build_tests = tests_opt.enabled() or (tests_opt.auto() and get_option('buildtype') in ['debug', 'debugoptimized'] and not sanitize)

# Hardened standard-library assertions in debug builds only. A std::clamp(v, lo, hi)
# with hi < lo aborts here (distro packagers enable this in release, so users see
# the same abort), surfacing inverted-bound bugs loudly during development so they
# can be routed through util::clampOrdered. Release stays unhardened on purpose: a
# not-yet-converted raw std::clamp there should degrade to a wrong-but-non-fatal
# value rather than abort a user's session (converted sites log and return lo via
# clampOrdered). The cost is a few precondition branches (not the heavy _GLIBCXX_DEBUG).
if get_option('buildtype') != 'release'
  if is_libcxx
    add_project_arguments('-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE', language: 'cpp')
  else
    add_project_arguments('-D_GLIBCXX_ASSERTIONS', language: 'cpp')
  endif
endif

# ── Development build optimizations (LLD, compressed DWARF) ──────────────────
# Keep release builds and packaging untouched (release uses its configured
# linker for LTO compatibility). NytheraLib is installed as a shared library
# into a prefix where build-directory .dwo sidecars are not installed and may
# be deleted or overwritten, so embed zstd-compressed DWARF directly instead
# of using -gsplit-dwarf.
if get_option('buildtype') != 'release'
  _user_set_linker = false
  foreach arg : get_option('c_link_args') + get_option('cpp_link_args')
    if arg.startswith('-fuse-ld=')
      _user_set_linker = true
    endif
  endforeach

  _dev_linker_args = []
  if not _user_set_linker and (cpp.get_id() == 'clang' or not get_option('b_lto'))
    if cpp.has_link_argument('-fuse-ld=lld') and cc.has_link_argument('-fuse-ld=lld')
      _dev_linker_args = ['-fuse-ld=lld']
      add_project_link_arguments('-fuse-ld=lld', language: ['c', 'cpp'])
    endif
  endif

  if get_option('debug')
    _dev_debug_flags = ['-gz=zstd']
    add_project_arguments(cc.get_supported_arguments(_dev_debug_flags), language: 'c')
    add_project_arguments(cpp.get_supported_arguments(_dev_debug_flags), language: 'cpp')
    if cpp.has_multi_link_arguments(_dev_linker_args + ['-Wl,--compress-debug-sections=zstd'])
      add_project_link_arguments('-Wl,--compress-debug-sections=zstd', language: ['c', 'cpp'])
    endif
  endif
endif

# ── Release-only optimizations ────────────────────────────────────────────────
if get_option('buildtype') == 'release'
  add_project_arguments(
    '-ffunction-sections', '-fdata-sections',
    language: ['c', 'cpp'],
  )
  add_project_link_arguments(
    '-Wl,--gc-sections', '-Wl,--as-needed',
    language: ['c', 'cpp'],
  )
endif

if get_option('native_optimizations')
  add_project_arguments('-march=native', '-mtune=native', language: ['c', 'cpp'])
endif

wayland_client_dep  = dependency('wayland-client')
wayland_protos_dep  = dependency('wayland-protocols')
#egl_dep             = dependency('egl')
#glesv2_dep          = dependency('glesv2')
wayland_egl_dep     = dependency('wayland-egl')
freetype2_dep       = dependency('freetype2')
fontconfig_dep      = dependency('fontconfig')
cairo_dep           = dependency('cairo')
cairo_ft_dep        = dependency('cairo-ft')
pango_dep           = dependency('pango', version: '>=1.50')
pangocairo_dep      = dependency('pangocairo')
pangoft2_dep        = dependency('pangoft2')
harfbuzz_dep        = dependency('harfbuzz')
librsvg_dep         = dependency('librsvg-2.0')
xkbcommon_dep       = dependency('xkbcommon')
glib_dep            = dependency('glib-2.0', include_type: 'system')
gobject_dep         = dependency('gobject-2.0', include_type: 'system')
gio_dep             = dependency('gio-2.0', include_type: 'system')
zlib_dep            = dependency('zlib')
curl_dep            = dependency('libcurl')
md4c_dep            = dependency('md4c')
nlohmann_dep        = dependency('nlohmann_json')
tomlplusplus_dep    = dependency('tomlplusplus')
toml11_dep = dependency('toml11', method: 'cmake', version: ['>=4.4', '<5'],
  modules: ['toml11::toml11'], include_type: 'system',
)
dl_dep              = cpp.find_library('dl', required: false)

egl_dep = dependency('egl', required: false)
gles2_dep = dependency('glesv2', required: false)


if not egl_dep.found()
  egl_dep = dependency('wayland-egl', required: false)
endif

if not egl_dep.found()
  egl_dep = dependency('epoxy')
endif

if not gles2_dep.found()
  gles2_dep = dependency('epoxy')
endif

# ── System: stb_image_resize2 and stb_image_write (header-only) ─────────────────────────────────
if not cc.has_header('stb/stb_image_resize2.h')
  error('stb/stb_image_resize2.h not found')
endif
if not cc.has_header('stb/stb_image_write.h')
  error('stb/stb_image_write.h not found')
endif

# ── System: libwebp (WebP decode; thumbnail and screenshot encode; demux for animations) ─
libwebp_dep       = dependency('libwebp', required: true)
libwebpdemux_dep  = dependency('libwebpdemux', required: true)

# ── System: libjxl (JPEG XL decode and screenshot encode) ─────────────────────
libjxl_dep          = dependency('libjxl', required: true)
libjxl_threads_dep  = dependency('libjxl_threads', required: true)

# Keep the existing system dependency option for the library's third-party code.
if get_option('system_libraries')
  if not cc.has_header('wuffs-v0.4.c')
    error('system_libraries: wuffs-v0.4.c not found')
  endif
  _wuffs_inc = []
  fzy_dep = cc.find_library('fzy', has_headers: ['fzy/match.h'])
  mcu_dep = cpp.find_library('material-color-utilities', has_headers: ['cpp/cam/hct.h'])
else
  _wuffs_inc = [include_directories('third_party/wuffs', is_system: true)]

  # ── Vendored: fzy matcher (C fuzzy scoring) ──────────────────────────────────
  # match.h sits under include/fzy/ to match the system install layout.
  _fzy_inc = include_directories('third_party/fzy/include', is_system: true)
  _fzy_lib = static_library('fzy',
    'third_party/fzy/src/match.c',
    include_directories: include_directories('third_party/fzy/include/fzy', is_system: true),
    c_args: ['-Wno-pedantic', '-Wno-conversion'],
    override_options: ['warning_level=0'],
    pic: true,
  )
  fzy_dep = declare_dependency(
    link_whole: _fzy_lib,
    include_directories: _fzy_inc,
  )

  # ── Vendored: Material Color Utilities (Google) ───────────────────────────────
  # Upstream uses #include "cpp/..." prefixes, so the include root is the
  # material_color_utilities/ dir itself. Built as a quiet static library.
  _mcu_sources = files(
    'third_party/material_color_utilities/cpp/blend/blend.cc',
    'third_party/material_color_utilities/cpp/cam/cam.cc',
    'third_party/material_color_utilities/cpp/cam/hct.cc',
    'third_party/material_color_utilities/cpp/cam/hct_solver.cc',
    'third_party/material_color_utilities/cpp/cam/viewing_conditions.cc',
    'third_party/material_color_utilities/cpp/contrast/contrast.cc',
    'third_party/material_color_utilities/cpp/dislike/dislike.cc',
    'third_party/material_color_utilities/cpp/dynamiccolor/dynamic_color.cc',
    'third_party/material_color_utilities/cpp/dynamiccolor/dynamic_scheme.cc',
    'third_party/material_color_utilities/cpp/dynamiccolor/material_dynamic_colors.cc',
    'third_party/material_color_utilities/cpp/palettes/tones.cc',
    'third_party/material_color_utilities/cpp/quantize/celebi.cc',
    'third_party/material_color_utilities/cpp/quantize/lab.cc',
    'third_party/material_color_utilities/cpp/quantize/wsmeans.cc',
    'third_party/material_color_utilities/cpp/quantize/wu.cc',
    'third_party/material_color_utilities/cpp/scheme/scheme_content.cc',
    'third_party/material_color_utilities/cpp/scheme/scheme_expressive.cc',
    'third_party/material_color_utilities/cpp/scheme/scheme_fidelity.cc',
    'third_party/material_color_utilities/cpp/scheme/scheme_fruit_salad.cc',
    'third_party/material_color_utilities/cpp/scheme/scheme_monochrome.cc',
    'third_party/material_color_utilities/cpp/scheme/scheme_neutral.cc',
    'third_party/material_color_utilities/cpp/scheme/scheme_rainbow.cc',
    'third_party/material_color_utilities/cpp/scheme/scheme_tonal_spot.cc',
    'third_party/material_color_utilities/cpp/scheme/scheme_vibrant.cc',
    'third_party/material_color_utilities/cpp/score/score.cc',
    'third_party/material_color_utilities/cpp/temperature/temperature_cache.cc',
    'third_party/material_color_utilities/cpp/utils/utils.cc',
  )
  _mcu_lib = static_library('material_color_utilities',
    _mcu_sources,
    include_directories: include_directories('third_party/material_color_utilities', is_system: true),
    cpp_args: ['-Wno-pedantic', '-Wno-conversion', '-Wno-shadow', '-Wno-unused-parameter'],
    override_options: ['warning_level=0'],
    pic: true,
  )
  mcu_dep = declare_dependency(
    link_whole: _mcu_lib,
    include_directories: include_directories('third_party/material_color_utilities', is_system: true),
  )

endif

wayland_scanner = find_program('wayland-scanner')
wayland_protos_dir = wayland_protos_dep.get_variable('pkgdatadir')
_protocol_headers = []
_protocol_sources = []
foreach protocol : [
  ['xdg-output-unstable-v1', wayland_protos_dir / 'unstable/xdg-output/xdg-output-unstable-v1.xml'],
  ['xdg-decoration-unstable-v1', wayland_protos_dir / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml'],
  ['xdg-shell', wayland_protos_dir / 'stable/xdg-shell/xdg-shell.xml'],
  ['xdg-dialog-v1', wayland_protos_dir / 'staging/xdg-dialog/xdg-dialog-v1.xml'],
  ['xdg-activation-v1', wayland_protos_dir / 'staging/xdg-activation/xdg-activation-v1.xml'],
  ['ext-background-effect-v1', wayland_protos_dir / 'staging/ext-background-effect/ext-background-effect-v1.xml'],
  ['fractional-scale-v1', wayland_protos_dir / 'staging/fractional-scale/fractional-scale-v1.xml'],
  ['viewporter', wayland_protos_dir / 'stable/viewporter/viewporter.xml'],
  ['text-input-unstable-v3', 'protocols/text-input-unstable-v3.xml'],
  ['cursor-shape-v1', 'protocols/cursor-shape-v1.xml'],
]
  name = protocol[0]
  xml = protocol[1]
  header = custom_target(name + '-client-header',
    input: xml,
    output: name + '-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
    install: true,
    install_tag: 'gui',
    install_dir: get_option('includedir') / 'nythera-lib',
  )
  _protocol_headers += header
  _protocol_sources += custom_target(name + '-client-source',
    input: xml,
    output: name + '-client-protocol.c',
    command: [wayland_scanner, 'public-code', '@INPUT@', '@OUTPUT@'],
    depends: header,
  )
endforeach

# wlr-layer-shell: 'namespace' is a C++ keyword; rename it in the generated
# header only (private-code is compiled as C so it's fine as-is).
_wlr_ls_xml = 'protocols/wlr-layer-shell-unstable-v1.xml'
_wlr_ls_h = custom_target('wlr-layer-shell-unstable-v1-client-header',
  input:   _wlr_ls_xml,
  output:  'wlr-layer-shell-unstable-v1-client-protocol.h',
  install: true,
  install_tag: 'gui',
  install_dir: get_option('includedir') / 'nythera-lib',
  command: [
    'sh', '-c',
    '"$1" client-header "$2" "$3" && sed -i s/namespace/name_space/g "$3"',
    '_', wayland_scanner.full_path(), '@INPUT@', '@OUTPUT@',
  ],
)
_wlr_ls_c = custom_target('wlr-layer-shell-unstable-v1-client-source',
  input:   _wlr_ls_xml,
  output:  'wlr-layer-shell-unstable-v1-client-protocol.c',
  command: [wayland_scanner, 'public-code', '@INPUT@', '@OUTPUT@'],
  depends: _wlr_ls_h,
)
_protocol_sources += _wlr_ls_c
_protocol_headers += _wlr_ls_h


subdir('src')

_nythera_compile_definitions = [
  '-DNYTHERA_INSTALL_PREFIX="' + get_option('prefix') + '"',
  '-DNYTHERA_INSTALL_DATADIR="' + get_option('datadir') + '"',
  '-DNYTHERA_LIB_INSTALL_PREFIX="' + get_option('prefix') + '"',
  '-DNYTHERA_LIB_INSTALL_DATADIR="' + get_option('datadir') + '"',
  '-DNYTHERA_VERSION="' + meson.project_version() + '"',
]

_nythera_cpp_args = [
  '-Wall', '-Wextra', '-Wno-missing-field-initializers', '-Wpedantic', '-Wconversion', '-Wshadow',
] + _nythera_compile_definitions


# Compile toml11 only into the editor. Keep its include flags and symbols
# private to NytheraLib; public callers use ordinary paths and TOML text.
toml_editor = static_library('nythera_toml_editor',
  'src/config/toml_persistence.cpp',
  dependencies: [toml11_dep, tomlplusplus_dep],
  include_directories: include_directories('src'),
  cpp_args: _nythera_cpp_args,
  gnu_symbol_visibility: 'hidden',
  pic: true,
)

# The privileged Files helper consumes the same engine without loading a user-prefix shared library.
checksum_dependencies = [gio_dep, dependency('libblake3'), dependency('libxxhash')]
# Install native code so the archive can be linked independently of the build's LTO settings.
checksum_cpp_args = _nythera_cpp_args + ['-fno-lto']
checksum_engine = static_library('nythera_checksum',
  'src/util/checksum_engine.cpp',
  dependencies: checksum_dependencies,
  include_directories: include_directories('src'),
  cpp_args: checksum_cpp_args,
  pic: true,
  install: true,
  install_tag: 'filesystem',
)

awakening_glyph_data = custom_target('awakening-glyph-data',
  input: 'assets/nythera-glyph-vector.svg',
  output: 'awakening_glyph_data.inc',
  command: [find_program('python3'), files('tools/generate-awakening-glyph.py'), '@INPUT@', '@OUTPUT@'],
)
alias_target('generated-headers', _protocol_headers + [awakening_glyph_data])

pkg = import('pkgconfig')
# Shell's template renderer also uses the library's Material Color Utilities.
# Install its headers with the implementation it was linked against.
pkg_extra_cflags = []
pkg_extra_libraries = []
if not get_option('system_libraries')
  install_subdir('third_party/material_color_utilities/cpp',
    install_dir: get_option('includedir') / 'nythera-lib' / 'detail',
    install_tag: 'theme',
    exclude_files: [
      'blend/blend.cc',
      'cam/cam.cc',
      'cam/hct.cc',
      'cam/hct_solver.cc',
      'cam/viewing_conditions.cc',
      'contrast/contrast.cc',
      'dislike/dislike.cc',
      'dynamiccolor/dynamic_color.cc',
      'dynamiccolor/dynamic_scheme.cc',
      'dynamiccolor/material_dynamic_colors.cc',
      'palettes/tones.cc',
      'quantize/celebi.cc',
      'quantize/lab.cc',
      'quantize/wsmeans.cc',
      'quantize/wu.cc',
      'scheme/scheme_content.cc',
      'scheme/scheme_expressive.cc',
      'scheme/scheme_fidelity.cc',
      'scheme/scheme_fruit_salad.cc',
      'scheme/scheme_monochrome.cc',
      'scheme/scheme_neutral.cc',
      'scheme/scheme_rainbow.cc',
      'scheme/scheme_tonal_spot.cc',
      'scheme/scheme_vibrant.cc',
      'score/score.cc',
      'temperature/temperature_cache.cc',
      'utils/utils.cc',
    ],
  )
  pkg_extra_cflags += ['-isystem${includedir}/nythera-lib/detail']
else
  pkg_extra_libraries += [mcu_dep]
endif

# Extracted services have their own SONAME and pkg-config interface.
# Discovery uses curl directly and has no dependency on the HTTP client.
module_deps = {}
module_targets = []
foreach name, module : _modules
  pc_name = 'nythera-' + name.replace('_', '-')
  public_deps = module.get('public_dependencies', [])
  requirements = []
  internal = []
  foreach parent : module.get('parents', ['core'])
    internal += module_deps[parent]
    requirements += 'nythera-' + parent.replace('_', '-')
  endforeach
  sources = module['sources'] + module.get('private_headers', [])
  archives = []
  if name == 'config'
    archives += toml_editor
  elif name == 'filesystem'
    archives += checksum_engine
  elif name == 'gui'
    sources += _protocol_sources + _protocol_headers + [awakening_glyph_data]
  endif
  target = shared_library('nythera_' + name,
    sources: sources,
    dependencies: public_deps + module['dependencies'] + internal,
    link_whole: archives,
    include_directories: [include_directories('src')] + module.get('includes', []),
    cpp_args: _nythera_cpp_args,
    version: meson.project_version(),
    soversion: module['soversion'],
    install_rpath: '$ORIGIN',
    install: true,
    install_tag: name,
  )
  module_targets += target
  pkg.generate(target,
    filebase: pc_name,
    name: pc_name,
    description: 'Nythera ' + name.replace('_', ' '),
    subdirs: 'nythera-lib',
    requires: requirements + public_deps,
    extra_cflags: name == 'theme' ? pkg_extra_cflags : [],
    libraries: name == 'theme' ? pkg_extra_libraries : [],
    variables: name == 'core' ? ['assetsdir=${datadir}/nythera-lib/assets'] : [],
  )
  module_deps += {name: declare_dependency(link_with: target, dependencies: internal + public_deps)}
endforeach

alias_target('nythera-modules', module_targets)

executable('awakening-preview',
  'tools/awakening-preview.cpp',
  dependencies: module_deps['widgets'],
  include_directories: include_directories('src'),
  cpp_args: _nythera_cpp_args,
  build_by_default: false,
)

pkg.generate(checksum_engine,
  filebase: 'nythera-checksum',
  name: 'Nythera checksum engine',
  description: 'Checksum engine for consumers that cannot load NytheraLib at runtime',
  subdirs: 'nythera-lib',
  requires: checksum_dependencies,
)

install_data('src/core/files/metadata/LICENSE.luciole', install_dir: get_option('datadir') / 'licenses' / 'nythera-lib',
  install_tag: 'metadata_documents')

install_subdir('assets',
  install_dir: get_option('datadir') / 'nythera-lib',
  install_tag: 'core',
)

install_data('src/net/discovery/LICENSE.luciole',
  rename: 'LICENSE.luciole-wsd',
  install_dir: get_option('datadir') / 'licenses' / 'nythera-lib',
  install_tag: 'discovery',
)

install_data('LICENSE',
  install_dir: get_option('datadir') / 'licenses' / 'nythera-lib',
  install_tag: 'core',
)
if not get_option('system_libraries')
  install_data('third_party/fzy/LICENSE',
    install_dir: get_option('datadir') / 'licenses' / 'nythera-lib',
    rename: 'fzy.txt', install_tag: 'core',
  )
  install_data('third_party/material_color_utilities/LICENSE',
    install_dir: get_option('datadir') / 'licenses' / 'nythera-lib',
    rename: 'material-color-utilities.txt', install_tag: 'theme',
  )
  install_data('third_party/wuffs/LICENSE-APACHE', 'third_party/wuffs/LICENSE-MIT',
    install_dir: get_option('datadir') / 'licenses' / 'nythera-lib',
    rename: ['wuffs-apache.txt', 'wuffs-mit.txt'], install_tag: 'imaging',
  )
endif

if build_tests
  test_deps = {}
  foreach name : ['theme', 'gui', 'widgets', 'filedialogs']
    test_deps += {name: declare_dependency(
      dependencies: module_deps[name],
      include_directories: include_directories('src', '.', 'tests'),
      compile_args: _nythera_compile_definitions,
      sources: name == 'theme' ? [] : _protocol_headers,
    )}
  endforeach

  core_test_dep = declare_dependency(
    dependencies: module_deps['core'],
    include_directories: include_directories('src', 'tests'),
    compile_args: _nythera_compile_definitions,
  )
  config_test_dep = declare_dependency(
    dependencies: module_deps['config'],
    include_directories: include_directories('src', 'tests'),
    compile_args: _nythera_compile_definitions,
  )
  _test_dependencies = {
    'freedesktop_key_file': [core_test_dep, module_deps['filesystem']],
    'icon_resolver': [core_test_dep, module_deps['filesystem']],
    'config_monitor': [config_test_dep],
    'config_sources': [config_test_dep],
    'declarative_schema': [config_test_dep],
    'state_store': [config_test_dep],
    'toml_persistence': [config_test_dep],
    'log': [core_test_dep, glib_dep],
    'process': [core_test_dep],
    'single_instance_lock': [core_test_dep],
    'spectrum_response': [core_test_dep],
    'string_utils': [core_test_dep],
    'work_scheduler': [core_test_dep],
    'audio_visualizer': [test_deps['widgets']],
    'waveform_render': [test_deps['widgets'], egl_dep, gles2_dep],
    'awakening_toggle': [test_deps['widgets'], librsvg_dep],
    'cairo_text_renderer': [test_deps['gui'], fontconfig_dep, pangocairo_dep, pangoft2_dep],
    'http_client': [core_test_dep, module_deps['network']],
    'pango_caret_map': [test_deps['gui'], pangocairo_dep],
    'selectable_label': [test_deps['widgets'], test_deps['gui'], pangocairo_dep],
    'metadata_service': [
      core_test_dep, module_deps['metadata_documents'], module_deps['metadata_media'], module_deps['metadata_images'],
      archive_dep, exiv2_dep, pixbuf_dep, sqlite_dep, gio_dep,
    ],
    'thumbnail_service': [test_deps['filedialogs'], zlib_dep],
    'file_dialog_mode': [test_deps['filedialogs']],
    'file_entry_row_layout': [test_deps['filedialogs']],
    'image_draw_alignment': [test_deps['widgets']],
    'checksum_engine': [core_test_dep, module_deps['filesystem']],
  }

  foreach test_name : ['animation_manager', 'application_theme', 'fixed_palette_json', 'scheme', 'theme_service']
    _test_dependencies += {test_name: [test_deps['theme']]}
  endforeach
  foreach test_name : ['cairo_glyph_renderer', 'input_area', 'input_dispatcher', 'surface_blur_region',
                       'surface_haze_render', 'wayland_output_scale', 'wayland_seat_keyboard']
    _test_dependencies += {test_name: [test_deps['gui']]}
  endforeach
  foreach test_name : ['avahi_discovery', 'network_discovery_merger', 'network_discovery_service',
                       'network_interfaces', 'nmap_discovery', 'ws_discovery_protocol']
    _test_dependencies += {test_name: [core_test_dep, module_deps['discovery']]}
  endforeach
  foreach test_name : ['ico_decoder', 'image_file_loader_data_uri', 'image_resize',
                       'image_source_log', 'jxl_decoder', 'webp_decoder']
    _test_dependencies += {test_name: [core_test_dep, module_deps['imaging']]}
  endforeach

  _lib_test_env = environment()
  _lib_test_env.set('NYTHERA_LIB_ASSETS_DIR', meson.project_source_root() / 'assets')

  _cpp_tests_by_suite = {
    'services': [
      'animation_manager', 'log', 'process',
      'single_instance_lock', 'spectrum_response', 'string_utils', 'time_format', 'work_scheduler',
    ],
    'filesystem': [
      'application_paths', 'checksum_engine', 'config_merge_symlink', 'file_dialog_mode',
      'file_watcher', 'inotify', 'resource_paths', 'thumbnail_service', 'metadata_service',
    ],
    'network': [
      'avahi_discovery', 'http_client', 'network_discovery_merger', 'network_discovery_service', 'network_interfaces',
      'nmap_discovery', 'ws_discovery_protocol',
    ],
    'controls': [
      'application_theme_settings', 'awakening_toggle', 'branded_application_bar', 'button_layout', 'detached_window', 'scene_animation', 'segmented', 'selectable_label', 'color_picker_measure',
      'grid_item_cursor', 'list_selection', 'picker_content', 'preview_pane_frame',
      'scrollbar_geometry', 'sidebar_pane', 'standard_toggle', 'stepper_input', 'table_header',
      'virtual_list_view', 'window_decorations',
    ],
    'rendering': [
      'audio_visualizer', 'cairo_glyph_renderer', 'cairo_text_renderer', 'fixed_palette_json', 'ico_decoder', 'pango_caret_map',
      'icon_resolver', 'image_draw_alignment', 'image_file_loader_data_uri', 'image_resize', 'image_source_log',
      'jxl_decoder', 'scheme', 'application_theme', 'theme_service', 'surface_blur_region', 'surface_haze_render',
      'waveform_render', 'webp_decoder',
    ],
    'layout': [
      'calendar_view_passed_event', 'file_entry_row_layout', 'flex_layout',
      'search_picker_selection', 'settings_frame', 'settings_layout', 'settings_search_nav',
      'virtual_grid_view_gesture',
    ],
    'configuration': [
      'cli_help', 'cli_parse',
      'config_monitor', 'config_sources', 'declarative_schema',
      'freedesktop_key_file', 'i18n_catalog', 'i18n_language_tag', 'state_store',
      'toml_persistence',
    ],
    'input': [
      'input_area', 'input_bidi', 'input_dispatcher', 'input_password_mode',
      'input_paste', 'input_read_only', 'input_readline_shortcuts', 'wayland_seat_keyboard',
    ],
    'wayland': [
      'wayland_output_scale',
    ],
  }

  foreach suite_name, suite_test_names : _cpp_tests_by_suite
    foreach test_name : suite_test_names
      test_exe = executable(test_name + '_test',
        sources: files('tests' / (test_name + '_test.cpp')),
        dependencies: _test_dependencies.get(test_name, [test_deps['widgets']]),
        override_options: ['b_ndebug=false'],
      )
      test_args = []
      if test_name == 'file_entry_row_layout'
        test_args = [meson.project_source_root() / 'assets']
      elif test_name == 'cairo_glyph_renderer'
        test_args = [meson.project_source_root() / 'assets' / 'fonts' / 'nythera-tabler.ttf',
                     meson.project_source_root() / 'assets' / 'fonts' / 'NytheraDisplay-Regular.ttf',
                     meson.project_source_root() / 'assets' / 'fonts' / 'tabler.json']
      endif
      test(test_name, test_exe, args: test_args, env: _lib_test_env, suite: suite_name)
    endforeach
  endforeach

  if not get_option('system_libraries')
    material_color_math_test = executable('material_color_math_test',
      sources: files('tests/material_color_math_test.cpp'),
      dependencies: [test_deps['theme'], mcu_dep.partial_dependency(includes: true)],
    )
    test('material_color_math', material_color_math_test, suite: 'rendering')
  endif

  tooltip_manager_test_exe = executable('tooltip_manager_test',
    sources: files('tests/tooltip_manager_test.cpp'),
    dependencies: test_deps['widgets'],
    override_options: ['b_ndebug=false'],
  )
  test('tooltip_manager', tooltip_manager_test_exe, env: _lib_test_env, timeout: 10, suite: 'controls')

  dbus_run_session = find_program('dbus-run-session', required: false)
  sdbus_cpp_test_dep = dependency('sdbus-c++', required: false)
  if dbus_run_session.found() and sdbus_cpp_test_dep.found()
    url_open_test_exe = executable('url_open_test',
      sources: files('tests/url_open_test.cpp'),
      dependencies: [core_test_dep, gio_dep, sdbus_cpp_test_dep],
      override_options: ['b_ndebug=false'],
    )
    url_open_test_env = environment()
    url_open_test_env.set('NYTHERA_LIB_ASSETS_DIR', meson.project_source_root() / 'assets')
    url_open_test_env.set('NYTHERA_TEST_PRIVATE_DBUS', '1')
    test('url_open', dbus_run_session, args: ['--', url_open_test_exe], env: url_open_test_env, suite: 'services')
  endif

  wayland_server_dep = dependency('wayland-server')
  xdg_shell_server_h = custom_target('xdg-shell-server-header',
    input: wayland_protos_dir / 'stable/xdg-shell/xdg-shell.xml',
    output: 'xdg-shell-server-protocol.h',
    command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'],
  )
  xdg_decoration_server_h = custom_target('xdg-decoration-unstable-v1-server-header',
    input: wayland_protos_dir / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml',
    output: 'xdg-decoration-unstable-v1-server-protocol.h',
    command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'],
  )
  toplevel_decoration_test_exe = executable('toplevel_decoration_test',
    sources: [files('tests/toplevel_decoration_test.cpp'), xdg_shell_server_h, xdg_decoration_server_h],
    dependencies: [test_deps['gui'], wayland_server_dep],
    override_options: ['b_ndebug=false'],
  )
  test('toplevel_decoration', toplevel_decoration_test_exe, env: _lib_test_env, timeout: 15, suite: 'wayland')

  native_data_transfer_test_exe = executable('native_data_transfer_test',
    sources: files('tests/native_data_transfer_test.cpp'),
    dependencies: [test_deps['gui'], wayland_server_dep],
    override_options: ['b_ndebug=false'],
  )
  test('native_data_transfer', native_data_transfer_test_exe, env: _lib_test_env, timeout: 15, suite: 'wayland')

  wlroots_test_dep = dependency('wlroots-0.20', required: false)
  if wlroots_test_dep.found()
    native_data_transfer_wlroots_test_exe = executable('native_data_transfer_wlroots_test',
      sources: files('tests/native_data_transfer_wlroots_test.cpp'),
      dependencies: [test_deps['gui'], wayland_server_dep, wlroots_test_dep],
      cpp_args: ['-DWLR_USE_UNSTABLE'],
      override_options: ['b_ndebug=false'],
    )
    test('native_data_transfer_wlroots', native_data_transfer_wlroots_test_exe, env: _lib_test_env, timeout: 15, suite: 'wayland')
  endif
endif
