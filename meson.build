# buildtype debugoptimized (-O2 -g): the plain debug build (-O0) made every redraw several times slower
project('rei', ['c', 'cpp'], default_options: ['cpp_std=c++20', 'warning_level=2', 'buildtype=debugoptimized'])

fs = import('fs')
add_project_arguments('-DREI_VERSION="' + fs.read('VERSION').strip() + '"', language: ['c', 'cpp'])  # shown by `rei --version`; the label of the installed version
if get_option('buildtype') in ['release', 'minsize', 'debugoptimized']
  add_project_arguments('-ffunction-sections', '-fdata-sections', language: ['c', 'cpp'])
  add_project_link_arguments('-Wl,--gc-sections', language: ['c', 'cpp'])
endif
cc = meson.get_compiler('c')
wayland_client = dependency('wayland-client')
pangocairo = dependency('pangocairo')
pangoft2 = dependency('pangoft2')
fontconfig = dependency('fontconfig')  # the shell font is chosen by an alias for "Sans" (src/shellfont.h)
gdkpixbuf = dependency('gdk-pixbuf-2.0')
capture_png = dependency('libpng', version: '>=1.6', required: false)
capture_png_args = capture_png.found() ? ['-DREI_HAVE_CAPTURE_PNG'] : []
rsvg = dependency('librsvg-2.0')
threads = dependency('threads')  # wallpaper decoding for transitions runs in worker threads
udev = dependency('libudev', required: false)
sdbus = dependency('libsystemd')  # sd-bus: the notification service talks D-Bus
pam = cc.find_library('pam')
xkb = dependency('xkbcommon')  # turns key codes into text for the launcher's search box

scanner = find_program('wayland-scanner')
xdg_xml = '/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml'
layer_xml = '/usr/share/wlr-protocols/unstable/wlr-layer-shell-unstable-v1.xml'
if not fs.exists(layer_xml)  # Void ships no wlr-protocols package: the vendored copy (v5; the shell binds v1)
  layer_xml = meson.project_source_root() / 'protocols/wlr-layer-shell-unstable-v1.xml'
endif
cursor_xml = '/usr/share/wayland-protocols/staging/cursor-shape/cursor-shape-v1.xml'
tablet_xml = '/usr/share/wayland-protocols/stable/tablet/tablet-v2.xml'
lock_xml = '/usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml'  # cursor-shape refers to its types
idle_xml = '/usr/share/wayland-protocols/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml'
ftl_xml = '/usr/share/wayland-protocols/staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml'  # the overview: live windows
capsrc_xml = '/usr/share/wayland-protocols/staging/ext-image-capture-source/ext-image-capture-source-v1.xml'
copycap_xml = '/usr/share/wayland-protocols/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml'
blur_xml = '/usr/share/wayland-protocols/staging/ext-background-effect/ext-background-effect-v1.xml'  # blur behind translucent shell surfaces (niri)
fscale_xml = '/usr/share/wayland-protocols/staging/fractional-scale/fractional-scale-v1.xml'  # sharp drawing at fractional scales (src/hidpi.h)
viewporter_xml = '/usr/share/wayland-protocols/stable/viewporter/viewporter.xml'

generated = []
foreach xml : [xdg_xml, layer_xml, cursor_xml, tablet_xml, lock_xml, idle_xml, blur_xml, ftl_xml, capsrc_xml, copycap_xml, fscale_xml, viewporter_xml]
  name = fs.stem(xml)
  generated += custom_target(name + '-header',
    input: xml,
    output: name + '-client-protocol.h',
    command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  generated += custom_target(name + '-code',
    input: xml,
    output: name + '-protocol.c',
    command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
endforeach

# The generated Wayland protocol code, compiled once and linked into every binary (was: recompiled per binary).
wlproto = static_library('wlproto', generated)
wlproto_dep = declare_dependency(link_with: wlproto)
# QR codes (src/qr/): qrcodegen, behind the shell's QR card, the launcher's clipboard QR and Phone Share.
qrcodegen = static_library('qrcodegen', 'src/qr/qrcodegen.c')
qrcodegen_dep = declare_dependency(link_with: qrcodegen)
common_deps = [wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb]

wallpaper_egl_deps = [dependency('egl', version: '>=1.5', required: false), dependency('glesv2', required: false),
                      dependency('wayland-egl', required: false)]
wallpaper_egl_sources = []
wallpaper_egl_args = []
if wallpaper_egl_deps[0].found() and wallpaper_egl_deps[1].found() and wallpaper_egl_deps[2].found()
  wallpaper_egl_sources = files('src/wallpaper_egl.cpp')
  wallpaper_egl_args = ['-DREI_HAVE_WALLPAPER_EGL']
else
  wallpaper_egl_deps = []
endif

# Vendored Google Material Color Utilities (Apache-2.0, absl stripped to C++20 stdlib).
mcu_inc = include_directories('src/third_party/material_color_utilities')
mcu_sources = files(
  'src/third_party/material_color_utilities/cpp/blend/blend.cc',
  'src/third_party/material_color_utilities/cpp/cam/cam.cc',
  'src/third_party/material_color_utilities/cpp/cam/hct.cc',
  'src/third_party/material_color_utilities/cpp/cam/hct_solver.cc',
  'src/third_party/material_color_utilities/cpp/cam/viewing_conditions.cc',
  'src/third_party/material_color_utilities/cpp/contrast/contrast.cc',
  'src/third_party/material_color_utilities/cpp/dislike/dislike.cc',
  'src/third_party/material_color_utilities/cpp/dynamiccolor/dynamic_color.cc',
  'src/third_party/material_color_utilities/cpp/dynamiccolor/dynamic_scheme.cc',
  'src/third_party/material_color_utilities/cpp/dynamiccolor/material_dynamic_colors.cc',
  'src/third_party/material_color_utilities/cpp/palettes/tones.cc',
  'src/third_party/material_color_utilities/cpp/quantize/celebi.cc',
  'src/third_party/material_color_utilities/cpp/quantize/lab.cc',
  'src/third_party/material_color_utilities/cpp/quantize/wsmeans.cc',
  'src/third_party/material_color_utilities/cpp/quantize/wu.cc',
  'src/third_party/material_color_utilities/cpp/scheme/scheme_content.cc',
  'src/third_party/material_color_utilities/cpp/scheme/scheme_expressive.cc',
  'src/third_party/material_color_utilities/cpp/scheme/scheme_fidelity.cc',
  'src/third_party/material_color_utilities/cpp/scheme/scheme_fruit_salad.cc',
  'src/third_party/material_color_utilities/cpp/scheme/scheme_monochrome.cc',
  'src/third_party/material_color_utilities/cpp/scheme/scheme_neutral.cc',
  'src/third_party/material_color_utilities/cpp/scheme/scheme_rainbow.cc',
  'src/third_party/material_color_utilities/cpp/scheme/scheme_tonal_spot.cc',
  'src/third_party/material_color_utilities/cpp/scheme/scheme_vibrant.cc',
  'src/third_party/material_color_utilities/cpp/score/score.cc',
  'src/third_party/material_color_utilities/cpp/temperature/temperature_cache.cc',
  'src/third_party/material_color_utilities/cpp/utils/utils.cc',
)
mcu = static_library('mcu', mcu_sources, include_directories: mcu_inc, cpp_args: ['-w'])
mcu_dep = declare_dependency(link_with: mcu, include_directories: mcu_inc)

rei_core_sources = files(
  'src/core/config.cpp',
  'src/core/filesystem.cpp',
  'src/core/http.cpp',
  'src/core/json.cpp',
  'src/core/process.cpp',
)
rei_cmd_sources = files(
  'src/commands/named_scheme.cpp',
  'src/commands/privacy.cpp',
  'src/commands/scheme.cpp',
  'src/commands/screenshot.cpp',
  'src/commands/wallpaper.cpp',
  'src/commands/webapp.cpp',
)

executable('rei', 'src/main.cpp', 'src/notify_dbus.c', 'src/tray_dbus.c', 'src/polkit_dbus.c',
  rei_core_sources, rei_cmd_sources,
  include_directories: include_directories('src'),
  cpp_args: capture_png_args + (udev.found() ? ['-DREI_HAVE_UDEV'] : []),
  dependencies: [wlproto_dep, common_deps, sdbus, threads, udev, capture_png, qrcodegen_dep, mcu_dep],
  install: true)

executable('rei-settings', 'src/settings.cpp',
  cpp_args: wallpaper_egl_args,
  dependencies: [wlproto_dep, common_deps],
  install: true)

text_input_xml = '/usr/share/wayland-protocols/unstable/text-input/text-input-unstable-v3.xml'
text_input = [
  custom_target('text-input-v3-header', input: text_input_xml, output: 'text-input-unstable-v3-client-protocol.h',
    command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@']),
  custom_target('text-input-v3-code', input: text_input_xml, output: 'text-input-unstable-v3-protocol.c',
    command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@']),
]
gio = dependency('gio-2.0')
gio_unix = dependency('gio-unix-2.0')
executable('rei-tools', 'src/tools.cpp', text_input,
  dependencies: [wlproto_dep, common_deps, threads, gio, qrcodegen_dep],
  install: true)

executable('rei-lock', 'src/lock.cpp',
  dependencies: [wlproto_dep, common_deps, pam, threads],
  install: true)

# Test build: unlocks itself after 16 seconds. Never installed or bound to a key.
executable('rei-lock-debug', 'src/lock.cpp',
  build_by_default: false,
  cpp_args: ['-DLOCK_DEBUG=16'],
  dependencies: [wlproto_dep, common_deps, pam, threads],
  install: false)

# The greetd login screen (src/greet.cpp): the lock screen's face on layer-shell surfaces of the
# greet-session's host compositor. Authentication goes to greetd, never to PAM directly, so no pam dep.
executable('rei-greet', 'src/greet.cpp',
  dependencies: [wlproto_dep, wayland_client, pangocairo, pangoft2, fontconfig, gdkpixbuf, rsvg, xkb, threads],
  install: true)

# Animation primitives (src/anim.h): frame-rate independent springs, easing curves and damping.
test('anim', executable('anim-test', 'tests/anim/test_anim.cpp', install: false))

# Where the desktop widgets are placed on screens of many sizes (src/deskplace.h): `meson test -C build`, or tests/desk/run.sh
test('deskplace', executable('deskplace-test', 'tests/desk/test_deskplace.cpp', install: false))

# The Markdown formatting of the Notes editor (src/mdedit.h): `meson test -C build`, or tests/md/run.sh
test('mdedit', executable('mdedit-test', 'tests/md/test_mdedit.cpp', install: false))

# The single-line text selection of the text fields (src/textsel.h): `meson test -C build`, or tests/text/run.sh
test('textsel', executable('textsel-test', 'tests/text/test_textsel.cpp', install: false))

# The geometry of the display arrangement editor (src/displaymap.h): `meson test -C build`, or tests/display/run.sh
test('displaymap', executable('displaymap-test', 'tests/display/test_displaymap.cpp', install: false))

# The Freeform board of the Tools window: shapes, concept links, undo and the file form (src/freeform.h): `meson test -C build`, or tests/freeform/run.sh
test('freeform', executable('freeform-test', 'tests/freeform/test_freeform.cpp', install: false))

# The per-monitor hot corner rules (src/hotcorners.h): `meson test -C build`, or tests/hotcorners/run.sh
test('hotcorners', executable('hotcorners-test', 'tests/hotcorners/test_hotcorners.cpp', install: false))

# What the graphics card is doing, from sysfs and nvidia-smi (src/gpuinfo.h): `meson test -C build`, or tests/gpu/run.sh
test('gpuinfo', executable('gpuinfo-test', 'tests/gpu/test_gpuinfo.cpp', install: false))

# The order and visibility of the Tools tabs (src/tools_tabs.h): `meson test -C build`, or tests/tools_tabs/run.sh
test('tools_tabs', executable('tools_tabs-test', 'tests/tools_tabs/test_tools_tabs.cpp', install: false))

# The workspaces a bar shows with several screens (src/wsmonitors.h): `meson test -C build`, or tests/wsmonitors/run.sh
test('wsmonitors', executable('wsmonitors-test', 'tests/wsmonitors/test_wsmonitors.cpp', install: false))

# The display name and the host name (src/identity.h): `meson test -C build`, or tests/identity/run.sh
test('identity', executable('identity-test', 'tests/identity/test_identity.cpp', install: false))

# Lock screen geometry and interactive grid state machine (src/lockgrid.h)
test('lock', executable('lock-test', 'tests/lock/test_lock.cpp', dependencies: [pangocairo], install: false))

# The Pattern Wallpaper styles (src/pattern.h): solid, sunflower spiral and penrose tiling
test('pattern', executable('pattern-test', 'tests/pattern/test_pattern.cpp', dependencies: [dependency('cairo')], install: false))

# The login screen's users, sessions, host configs and greetd wire shapes (src/greetdata.h, src/greetproto.h)
test('greetdata', executable('greetdata-test', 'tests/greet/test_greetdata.cpp', install: false, dependencies: threads))

# The shared flat JSON reader (src/jsonmini.h): the escape round-trips the old per-binary copies got wrong.
test('json', executable('json-test', 'tests/json/test_jsonmini.cpp', install: false))

if capture_png.found()
  # The fast PNG path of the screenshot overlay (src/capture_png.h): plain RGB is read, tagged RGB falls back.
  test('capture_png', executable('capture-png-test', 'tests/capture/test_capture_png.cpp',
    dependencies: [pangocairo, capture_png], install: false))
endif

# The centralized file and JSON helpers (src/fileutil.h): homeDir, stateDir,
# cacheDir, configPath, jsonValue, wipeStr.
test('fileutil', executable('fileutil-test', 'tests/fileutil/test_fileutil.cpp', install: false))

# Native core utilities, named schemes, and Material Color Utilities generation.
test('commands', executable('commands-test', 'tests/commands/test_commands.cpp',
  rei_core_sources, rei_cmd_sources,
  include_directories: include_directories('src'),
  dependencies: [gdkpixbuf, mcu_dep, threads],
  install: false))

# The list parsing of the autostart script (scripts/autostart.sh): `meson test -C build`.
test('autostart', find_program('sh'), args: files('tests/autostart/test_autostart.sh'), timeout: 30)

# The runtime installer refuses unsafe destinations and copies the expected tree.
test('install_runtime', find_program('sh'), args: files('tests/install_runtime/test_install_runtime.sh'), timeout: 30)

# Phone Share (src/phone_share.h): the file name rules, the multipart reader and the HTTP server on loopback.
test('phone', executable('phone-test', 'tests/phone/test_phone.cpp', dependencies: threads, install: false), timeout: 60)

# Python script tests (they existed but only ran by hand: no meson entry)
python3 = find_program('python3', required: false)
if python3.found()
  test('audio_devices', python3, args: files('tests/audio/test_audio_devices.py'), timeout: 60)
  test('file_defaults', python3, args: files('tests/file_defaults/test_file_defaults.py'), timeout: 60)
  test('mangoconf', python3, args: files('tests/mangoconf/test_mangoconf.py'), timeout: 60)
  test('matugen', python3, args: files('tests/matugen/test_matugen.py'), timeout: 180)
endif

# Headless media integration: real shell code with a temporary fake playerctl.
test('media', executable('media-test', 'tests/media/test_media.cpp',
  'src/notify_dbus.c', 'src/tray_dbus.c', 'src/polkit_dbus.c', rei_core_sources, rei_cmd_sources,
  include_directories: include_directories('src'),
  cpp_args: ['-O0', '-g0'],
  dependencies: [wlproto_dep, common_deps, sdbus, threads, qrcodegen_dep, mcu_dep],
  install: false))

# Application lifecycle, session D-Bus discovery, SNI tray watcher and window restoration.
test('lifecycle', executable('lifecycle-test', 'tests/lifecycle/test_lifecycle.cpp',
  'src/notify_dbus.c', 'src/tray_dbus.c', 'src/polkit_dbus.c', rei_core_sources, rei_cmd_sources,
  include_directories: include_directories('src'),
  cpp_args: ['-O0', '-g0'],
  dependencies: [wlproto_dep, common_deps, sdbus, threads, qrcodegen_dep, mcu_dep],
  install: false), timeout: 60)

# The bar layout cache (src/parts/02_layout_data.inc): a layout is reused while its inputs are equal.
test('layout', executable('layout-test', 'tests/layout/test_layout.cpp',
  'src/notify_dbus.c', 'src/tray_dbus.c', 'src/polkit_dbus.c', rei_core_sources, rei_cmd_sources,
  include_directories: include_directories('src'),
  cpp_args: ['-O0', '-g0'],
  dependencies: [wlproto_dep, common_deps, sdbus, threads, qrcodegen_dep, mcu_dep],
  install: false), timeout: 60)

# The separate programs of the shell are optional (meson_options.txt): `apps` says which ones are built.
apps = get_option('apps')

# Player: the music player. ffmpeg decodes, PipeWire plays, TagLib reads the tags (src/player/). It is built only when the three libraries are there:
# a machine without them gets the rest of the shell (and no Player) instead of a failed build.
pipewire = dependency('libpipewire-0.3', required: false)
avformat = dependency('libavformat', required: false)
avcodec = dependency('libavcodec', required: false)
avutil = dependency('libavutil', required: false)
swresample = dependency('libswresample', required: false)
taglib = dependency('taglib', required: false)
if 'player' in apps and pipewire.found() and avformat.found() and avcodec.found() and avutil.found() and swresample.found() and taglib.found()
  player_audio = [pipewire, avformat, avcodec, avutil, swresample, taglib, threads]

  executable('rei-player', 'src/player/player.cpp', 'src/player/engine.cpp', 'src/player/mpris.cpp',
    dependencies: [wlproto_dep, common_deps, sdbus, player_audio],
    install: true)

  # The audio engine of Player without a sound card: `meson test -C build` (it plays a file of ~/Music through a fake output and skips without one)
  test('player_engine', executable('player-engine-test', 'tests/player/test_engine.cpp', 'src/player/engine.cpp', dependencies: player_audio, install: false), timeout: 60)
  # The editing of the queue of Player (moving, removing, favorites): plain C++, no libraries.
  test('player_queue', executable('player-queue-test', 'tests/player/test_queue.cpp', install: false))
  test('player_download', executable('player-download-test', 'tests/player/test_download.cpp', install: false))
elif 'player' in apps
  message('Player (the music player) is not built: it needs libpipewire, ffmpeg (libavformat, libavcodec, libswresample) and taglib')
endif

if 'files' in apps
  # Files: the file manager (src/files/). Light on purpose: no libraries beyond the ones every window of the shell already uses.
  executable('rei-files', 'src/files/files.cpp',
    dependencies: [wlproto_dep, common_deps, threads, gio, gio_unix],
    install: true)
  test('files-git', executable('files-git-test', 'tests/files/test_git.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
  test('files-openwith', executable('files-openwith-test', 'tests/files/test_openwith.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
  test('files-appdefault', executable('files-appdefault-test', 'tests/files/test_appdefault.cpp', cpp_args: ['-O1'], dependencies: [gio, gio_unix], install: false), timeout: 30)

  # The file chooser of the system (src/portal_chooser.c): xdg-desktop-portal asks it for the dialogs of other programs and it opens Files in --pick mode.
  executable('rei-portal-filechooser', 'src/portal_chooser.c', dependencies: [sdbus], install: true)
endif

if 'text' in apps
  # Text: the text editor (src/editor/). Its own libraries are only the ones every window of the shell uses; the highlighter and the document are tested alone.
  executable('rei-text', 'src/editor/editor.cpp',
    dependencies: [wlproto_dep, common_deps, threads],
    install: true)
  test('editor', executable('editor-test', 'tests/editor/test_editor.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

if 'images' in apps
  # Images: the image viewer with annotations (src/images/). The model of the edits (marks, undo, turn and mirror) is tested alone.
  executable('rei-images', 'src/images/images.cpp',
    dependencies: [wlproto_dep, common_deps, threads, gio],
    install: true)
  test('images', executable('images-test', 'tests/images/test_images.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

if 'calculator' in apps
  # Calculator: the calculator (src/calc/). The maths (parser, functions, bases, number format) is in engine.h and is tested alone.
  executable('rei-calculator', 'src/calc/calculator.cpp',
    dependencies: [wlproto_dep, common_deps, threads],
    install: true)
  test('calc', executable('calc-test', 'tests/calc/test_calc.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

# Viewer: the document viewer (src/pdf/). poppler reads and draws the pages in a thread of its own; where the pages go (zoom, turn, fit) is tested alone.
poppler_glib = dependency('poppler-glib', required: false)
if 'viewer' in apps and poppler_glib.found()
  gesture_xml = '/usr/share/wayland-protocols/unstable/pointer-gestures/pointer-gestures-unstable-v1.xml'
  gesture_header = custom_target('pointer-gestures-header', input: gesture_xml,
    output: 'pointer-gestures-unstable-v1-client-protocol.h', command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  gesture_code = custom_target('pointer-gestures-code', input: gesture_xml,
    output: 'pointer-gestures-unstable-v1-protocol.c', command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
  executable('rei-viewer', 'src/pdf/viewer.cpp', gesture_header, gesture_code,
    dependencies: [wlproto_dep, common_deps, threads, poppler_glib],
    install: true)
  test('pdf', executable('pdf-test', 'tests/pdf/test_pdf.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

# Videos: the video player (src/video/). libmpv decodes and renders in software into the shared-memory buffers; the controls are drawn over it.
mpv_lib = dependency('mpv', required: false)
if not mpv_lib.found()
  # mpv.pc lists mpv's whole private ffmpeg stack, which the player never includes; libmpv itself is enough.
  mpv_lib = meson.get_compiler('cpp').find_library('mpv', required: false)
endif
if 'videos' in apps and mpv_lib.found()
  executable('rei-videos', 'src/video/videos.cpp',
    dependencies: [wlproto_dep, common_deps, threads, mpv_lib],
    install: true)
  test('video', executable('video-test', 'tests/video/test_video.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif

if 'software' in apps
  # Software: the software store (src/software/). It asks flatpak, pacman and (when switched on) the AUR helper; the parsers of what they print are tested alone.
  software_jxl = dependency('libjxl', required: false)
  software_args = []
  software_deps = [wlproto_dep, common_deps, threads]
  if software_jxl.found()
    software_args += ['-DSOFTWARE_HAVE_JXL']
    software_deps += [software_jxl]
  endif
  executable('rei-software', 'src/software/software.cpp',
    cpp_args: software_args, dependencies: software_deps, install: true)
  test('software', executable('software-test', 'tests/software/test_software.cpp', cpp_args: ['-O1'], install: false), timeout: 30)
endif
