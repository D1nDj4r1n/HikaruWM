hikaru_inc = include_directories('.')
# log and pow live in libm on glibc, not in libc. A static library does not
# remember which shared libraries it needs. The dependency has to be listed
# here or test_core and test_config fail to link under --no-undefined.
libm_dep = meson.get_compiler('c').find_library('m')

hikaru_core = static_library(
  'hikaru_core',
  'hikaru_core.c',
  include_directories: hikaru_inc,
  dependencies: libm_dep,
  install: false
)

hikaru_dep = declare_dependency(
  include_directories: hikaru_inc,
  link_with: hikaru_core,
  dependencies: libm_dep
)

wayland_server_dep = dependency('wayland-server', version: '>=1.24')
wlroots_dep = dependency('wlroots-0.20', version: ['>=0.20.2', '<0.21'])
pixman_dep = dependency('pixman-1', version: '>=0.43')
xkb_dep = dependency('xkbcommon', version: '>=1.8')

hikaru_wlroots_args = ['-DWLR_USE_UNSTABLE'] + posix_args
libsystemd_dep = dependency('libsystemd', required: get_option('logind'))
hikaru_logind_args = ['-D_GNU_SOURCE']
if libsystemd_dep.found()
  hikaru_logind_args += ['-DHIKARU_HAS_LIBSYSTEMD']
endif
hikaru_logind = static_library('hikaru_logind', 'hikaru_logind.c',
  dependencies: [hikaru_dep, wayland_server_dep] + (libsystemd_dep.found() ? [libsystemd_dep] : []),
  c_args: hikaru_logind_args)
hikaru_logind_dep = declare_dependency(
  link_with: hikaru_logind,
  include_directories: hikaru_inc,
  dependencies: [hikaru_dep, wayland_server_dep] + (libsystemd_dep.found() ? [libsystemd_dep] : [])
)

wayland_scanner = find_program('wayland-scanner')
hikaru_protocol_dir = meson.project_source_root() / 'protocols'
layer_shell_header = custom_target('layer-shell server header',
  input: hikaru_protocol_dir / 'wlr-layer-shell-unstable-v1.xml',
  output: 'wlr-layer-shell-unstable-v1-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
layer_shell_client_header = custom_target('layer-shell client header',
  input: hikaru_protocol_dir / 'wlr-layer-shell-unstable-v1.xml',
  output: 'wlr-layer-shell-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
layer_shell_protocol_code = custom_target('layer-shell protocol code',
  input: hikaru_protocol_dir / 'wlr-layer-shell-unstable-v1.xml',
  output: 'wlr-layer-shell-unstable-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
output_power_header = custom_target('output-power server header',
  input: hikaru_protocol_dir / 'wlr-output-power-management-unstable-v1.xml',
  output: 'wlr-output-power-management-unstable-v1-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
output_power_client_header = custom_target('output-power client header',
  input: hikaru_protocol_dir / 'wlr-output-power-management-unstable-v1.xml',
  output: 'wlr-output-power-management-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
screencopy_header = custom_target('screencopy server header',
  input: hikaru_protocol_dir / 'wlr-screencopy-unstable-v1.xml',
  output: 'wlr-screencopy-unstable-v1-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
screencopy_client_header = custom_target('screencopy client header',
  input: hikaru_protocol_dir / 'wlr-screencopy-unstable-v1.xml',
  output: 'wlr-screencopy-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
screencopy_protocol_code = custom_target('screencopy protocol code',
  input: hikaru_protocol_dir / 'wlr-screencopy-unstable-v1.xml',
  output: 'wlr-screencopy-unstable-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

xcb_dep = dependency('xcb', required: get_option('xwayland'))
xcb_icccm_dep = dependency('xcb-icccm', required: get_option('xwayland'))
xcb_ewmh_dep = dependency('xcb-ewmh', required: get_option('xwayland'))
have_xwayland = wlroots_dep.get_variable(pkgconfig: 'have_xwayland', default_value: 'false') == 'true'
hikaru_has_xwayland = have_xwayland and xcb_dep.found() and xcb_icccm_dep.found() and xcb_ewmh_dep.found()
if get_option('xwayland').enabled() and not hikaru_has_xwayland
  error('XWayland was requested, but wlroots or xcb development files are missing')
endif
if get_option('xwayland').disabled()
  hikaru_has_xwayland = false
endif
if hikaru_has_xwayland
  hikaru_wlroots_args += ['-DHIKARU_HAS_XWAYLAND']
endif

# Absolute: the sample configuration is installed here, and FreeBSD ports and
# a /usr/local prefix put it under /usr/local/etc rather than /etc.
hikaru_sysconfdir = get_option('prefix') / get_option('sysconfdir')
hikaru_config = static_library(
  'hikaru_config',
  'hikaru_config.c',
  dependencies: [hikaru_dep, xkb_dep],
  c_args: posix_args + ['-DHIKARU_SYSCONFDIR="' + hikaru_sysconfdir + '"']
)
hikaru_config_dep = declare_dependency(
  link_with: hikaru_config,
  dependencies: [hikaru_dep, xkb_dep]
)

hikaru_output = static_library(
  'hikaru_output',
  'hikaru_output.c',
  output_power_header,
  dependencies: [hikaru_dep, hikaru_config_dep, wayland_server_dep, wlroots_dep, pixman_dep],
  c_args: hikaru_wlroots_args
)
hikaru_output_dep = declare_dependency(
  link_with: hikaru_output,
  dependencies: [hikaru_dep, hikaru_config_dep, wayland_server_dep, wlroots_dep, pixman_dep],
  compile_args: hikaru_wlroots_args
)

wayland_protocols = dependency('wayland-protocols')
xdg_xml = wayland_protocols.get_variable(pkgconfig: 'pkgdatadir') / 'stable/xdg-shell/xdg-shell.xml'
protocols_dir = wayland_protocols.get_variable(pkgconfig: 'pkgdatadir')
xdg_server_header = custom_target('xdg-shell server header',
  input: xdg_xml, output: 'xdg-shell-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
xdg_client_header = custom_target('xdg-shell client header',
  input: xdg_xml, output: 'xdg-shell-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
xdg_protocol_code = custom_target('xdg-shell protocol code',
  input: xdg_xml, output: 'xdg-shell-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
pointer_constraints_header = custom_target('pointer-constraints server header',
  input: protocols_dir / 'unstable/pointer-constraints/pointer-constraints-unstable-v1.xml',
  output: 'pointer-constraints-unstable-v1-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
pointer_constraints_client_header = custom_target('pointer-constraints client header',
  input: protocols_dir / 'unstable/pointer-constraints/pointer-constraints-unstable-v1.xml',
  output: 'pointer-constraints-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
pointer_constraints_protocol_code = custom_target('pointer-constraints protocol code',
  input: protocols_dir / 'unstable/pointer-constraints/pointer-constraints-unstable-v1.xml',
  output: 'pointer-constraints-unstable-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
relative_pointer_client_header = custom_target('relative-pointer client header',
  input: protocols_dir / 'unstable/relative-pointer/relative-pointer-unstable-v1.xml',
  output: 'relative-pointer-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
relative_pointer_protocol_code = custom_target('relative-pointer protocol code',
  input: protocols_dir / 'unstable/relative-pointer/relative-pointer-unstable-v1.xml',
  output: 'relative-pointer-unstable-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
pointer_gestures_client_header = custom_target('pointer-gestures client header',
  input: protocols_dir / 'unstable/pointer-gestures/pointer-gestures-unstable-v1.xml',
  output: 'pointer-gestures-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
pointer_gestures_protocol_code = custom_target('pointer-gestures protocol code',
  input: protocols_dir / 'unstable/pointer-gestures/pointer-gestures-unstable-v1.xml',
  output: 'pointer-gestures-unstable-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
cursor_shape_header = custom_target('cursor-shape server header',
  input: protocols_dir / 'staging/cursor-shape/cursor-shape-v1.xml',
  output: 'cursor-shape-v1-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
content_type_header = custom_target('content-type server header',
  input: protocols_dir / 'staging/content-type/content-type-v1.xml',
  output: 'content-type-v1-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
content_type_protocol_code = custom_target('content-type protocol code',
  input: protocols_dir / 'staging/content-type/content-type-v1.xml',
  output: 'content-type-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
tablet_header = custom_target('tablet server header',
  input: protocols_dir / 'unstable/tablet/tablet-unstable-v2.xml',
  output: 'tablet-unstable-v2-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
session_lock_xml = protocols_dir / 'staging/ext-session-lock/ext-session-lock-v1.xml'
session_lock_client_header = custom_target('session-lock client header',
  input: session_lock_xml, output: 'ext-session-lock-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
session_lock_protocol_code = custom_target('session-lock protocol code',
  input: session_lock_xml, output: 'ext-session-lock-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

decoration_client_header = custom_target('xdg-decoration client header',
  input: protocols_dir / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml',
  output: 'xdg-decoration-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
decoration_protocol_code = custom_target('xdg-decoration protocol code',
  input: protocols_dir / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml',
  output: 'xdg-decoration-unstable-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
fractional_client_header = custom_target('fractional-scale client header',
  input: protocols_dir / 'staging/fractional-scale/fractional-scale-v1.xml',
  output: 'fractional-scale-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
fractional_protocol_code = custom_target('fractional-scale protocol code',
  input: protocols_dir / 'staging/fractional-scale/fractional-scale-v1.xml',
  output: 'fractional-scale-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
presentation_client_header = custom_target('presentation-time client header',
  input: protocols_dir / 'stable/presentation-time/presentation-time.xml',
  output: 'presentation-time-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
presentation_protocol_code = custom_target('presentation-time protocol code',
  input: protocols_dir / 'stable/presentation-time/presentation-time.xml',
  output: 'presentation-time-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
text_input_client_header = custom_target('text-input client header',
  input: protocols_dir / 'unstable/text-input/text-input-unstable-v3.xml',
  output: 'text-input-unstable-v3-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
text_input_protocol_code = custom_target('text-input protocol code',
  input: protocols_dir / 'unstable/text-input/text-input-unstable-v3.xml',
  output: 'text-input-unstable-v3-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
idle_notify_client_header = custom_target('idle-notify client header',
  input: protocols_dir / 'staging/ext-idle-notify/ext-idle-notify-v1.xml',
  output: 'ext-idle-notify-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
idle_notify_protocol_code = custom_target('idle-notify protocol code',
  input: protocols_dir / 'staging/ext-idle-notify/ext-idle-notify-v1.xml',
  output: 'ext-idle-notify-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
viewporter_client_header = custom_target('viewporter client header',
  input: protocols_dir / 'stable/viewporter/viewporter.xml',
  output: 'viewporter-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
viewporter_protocol_code = custom_target('viewporter protocol code',
  input: protocols_dir / 'stable/viewporter/viewporter.xml',
  output: 'viewporter-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
content_type_client_header = custom_target('content-type client header',
  input: protocols_dir / 'staging/content-type/content-type-v1.xml',
  output: 'content-type-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
content_type_client_code = custom_target('content-type client code',
  input: protocols_dir / 'staging/content-type/content-type-v1.xml',
  output: 'content-type-v1-client-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
security_context_client_header = custom_target('security-context client header',
  input: protocols_dir / 'staging/security-context/security-context-v1.xml',
  output: 'security-context-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
security_context_protocol_code = custom_target('security-context protocol code',
  input: protocols_dir / 'staging/security-context/security-context-v1.xml',
  output: 'security-context-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
idle_inhibit_client_header = custom_target('idle-inhibit client header',
  input: protocols_dir / 'unstable/idle-inhibit/idle-inhibit-unstable-v1.xml',
  output: 'idle-inhibit-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
idle_inhibit_protocol_code = custom_target('idle-inhibit protocol code',
  input: protocols_dir / 'unstable/idle-inhibit/idle-inhibit-unstable-v1.xml',
  output: 'idle-inhibit-unstable-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
shortcuts_inhibit_client_header = custom_target('shortcuts-inhibit client header',
  input: protocols_dir / 'unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml',
  output: 'keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
shortcuts_inhibit_protocol_code = custom_target('shortcuts-inhibit protocol code',
  input: protocols_dir / 'unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml',
  output: 'keyboard-shortcuts-inhibit-unstable-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
activation_client_header = custom_target('xdg-activation client header',
  input: protocols_dir / 'staging/xdg-activation/xdg-activation-v1.xml',
  output: 'xdg-activation-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
activation_protocol_code = custom_target('xdg-activation protocol code',
  input: protocols_dir / 'staging/xdg-activation/xdg-activation-v1.xml',
  output: 'xdg-activation-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
primary_selection_client_header = custom_target('primary-selection client header',
  input: protocols_dir / 'unstable/primary-selection/primary-selection-unstable-v1.xml',
  output: 'primary-selection-unstable-v1-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
primary_selection_protocol_code = custom_target('primary-selection protocol code',
  input: protocols_dir / 'unstable/primary-selection/primary-selection-unstable-v1.xml',
  output: 'primary-selection-unstable-v1-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
# wayland-protocols ships input-method-v1 only. The v2 XML stays in-tree.
input_method_xml = hikaru_protocol_dir / 'input-method-unstable-v2.xml'
input_method_client_header = custom_target('input-method client header',
  input: input_method_xml, output: 'input-method-unstable-v2-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
input_method_protocol_code = custom_target('input-method protocol code',
  input: input_method_xml, output: 'input-method-unstable-v2-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

hikaru_process = static_library('hikaru_process', 'hikaru_process.c',
  dependencies: wayland_server_dep, c_args: posix_args)
hikaru_process_dep = declare_dependency(link_with: hikaru_process,
  include_directories: hikaru_inc, dependencies: wayland_server_dep)

hikaru_peer = static_library('hikaru_peer', 'hikaru_peer.c', dependencies: hikaru_dep)
hikaru_peer_dep = declare_dependency(link_with: hikaru_peer, dependencies: hikaru_dep)

hikaru_text = static_library('hikaru_text', 'hikaru_text.c',
  dependencies: wayland_server_dep, c_args: posix_args)
hikaru_text_dep = declare_dependency(link_with: hikaru_text, include_directories: hikaru_inc,
  dependencies: wayland_server_dep)

hikaru_shell_deps = [hikaru_output_dep, hikaru_logind_dep, hikaru_process_dep, hikaru_peer_dep, hikaru_text_dep]
if hikaru_has_xwayland
  hikaru_shell_deps += [xcb_dep, xcb_icccm_dep, xcb_ewmh_dep]
endif

hikaru_shell = static_library('hikaru_shell',
  ['hikaru_shell.c', 'hikaru_lock.c', 'hikaru_xwayland.c', 'hikaru_layer.c',
   'hikaru_screencopy.c', 'hikaru_jail.c', 'hikaru_clipboard.c'],
  xdg_server_header, pointer_constraints_header, cursor_shape_header, content_type_header,
  content_type_protocol_code, tablet_header, layer_shell_header, screencopy_header,
  screencopy_protocol_code,
  dependencies: hikaru_shell_deps,
  c_args: hikaru_wlroots_args)
hikaru_shell_dep = declare_dependency(link_with: hikaru_shell,
  dependencies: [hikaru_output_dep, hikaru_process_dep, hikaru_peer_dep], sources: xdg_server_header)

hikaru_ipc = static_library(
  'hikaru_ipc',
  'hikaru_ipc.c',
  dependencies: hikaru_shell_dep
)
hikaru_ipc_dep = declare_dependency(
  link_with: hikaru_ipc,
  dependencies: hikaru_shell_dep
)

libinput_dep = dependency('libinput')
hikaru_input = static_library('hikaru_input', 'hikaru_input.c', 'hikaru_renderer.c',
  cursor_shape_header, pointer_constraints_header, tablet_header,
  dependencies: [hikaru_shell_dep, hikaru_config_dep, hikaru_process_dep, xkb_dep, libinput_dep])
hikaru_input_dep = declare_dependency(link_with: hikaru_input,
  dependencies: [hikaru_shell_dep, hikaru_config_dep, hikaru_process_dep, xkb_dep, libinput_dep])

hikaru_wallpaper_path = get_option('prefix') / get_option('datadir') / 'hikaru' / 'wallpapers' / 'hikaru-main.png'
hikaru_runtime = executable(
  'hikaru',
  'hikaru_runtime.c',
  dependencies: [hikaru_input_dep, hikaru_ipc_dep],
  c_args: [
    '-DHIKARU_VERSION="' + meson.project_version() + '"',
    '-DHIKARU_WALLPAPER_PATH="' + hikaru_wallpaper_path + '"',
    '-DHIKARU_SYSCONFDIR="' + hikaru_sysconfdir + '"',
    '-D_GNU_SOURCE'
  ],
  install: true
)

# hikaru-bar: a separate Wayland client, never part of the compositor.
bar_fcft_dep = dependency('fcft', version: '>=3.0', required: false)
bar_wayland_client_dep = dependency('wayland-client', version: '>=1.22', required: get_option('bar'))
if not bar_fcft_dep.found() and bar_wayland_client_dep.found()
  # FreeBSD 14's freetype2.pc requires bzip2, which has no .pc file there,
  # so pkg-config cannot resolve an installed fcft. fcft's public header
  # needs only pixman: link the library from wayland-client's prefix.
  bar_cc = meson.get_compiler('c')
  bar_fcft_include = '-I' + bar_wayland_client_dep.get_variable(pkgconfig: 'includedir')
  bar_fcft_lib = bar_cc.find_library('fcft', required: false,
    dirs: [bar_wayland_client_dep.get_variable(pkgconfig: 'libdir')])
  if bar_fcft_lib.found() and bar_cc.has_header_symbol('fcft/fcft.h', 'fcft_rasterize_char_utf32',
      args: [bar_fcft_include], dependencies: pixman_dep)
    bar_fcft_dep = declare_dependency(compile_args: [bar_fcft_include], dependencies: [bar_fcft_lib, pixman_dep])
    message('fcft: pkg-config cannot resolve it; using the installed library directly')
  endif
endif
if get_option('bar').enabled() and not bar_fcft_dep.found()
  error('-Dbar=enabled needs fcft (and tllist for its pkg-config file)')
endif
hikaru_has_bar = bar_fcft_dep.found() and bar_wayland_client_dep.found()
if hikaru_has_bar
  # The pure parts, also linked by the unit tests: parsing and the icons.
  hikaru_bar_pure = static_library('hikaru_bar_pure', 'bar/bar_model.c', 'bar/bar_icons.c',
    c_args: posix_args, dependencies: libm_dep)
  hikaru_bar = executable(
    'hikaru-bar',
    'bar/bar_main.c',
    'bar/bar_render.c',
    'bar/bar_probe.c',
    layer_shell_client_header,
    layer_shell_protocol_code,
    xdg_protocol_code,
    link_with: hikaru_bar_pure,
    c_args: ['-DHIKARU_VERSION="' + meson.project_version() + '"'] + posix_args,
    dependencies: [bar_wayland_client_dep, pixman_dep, bar_fcft_dep, libm_dep],
    install: true
  )
  install_man(meson.project_source_root() / 'data' / 'man' / 'hikaru-bar.1')
endif

hikaructl = executable(
  'hikaructl',
  'hikaru_ctl.c',
  c_args: ['-DHIKARU_VERSION="' + meson.project_version() + '"'] + posix_args,
  install: true
)

install_data(
  meson.project_source_root() / 'data' / 'hikaru.desktop',
  install_dir: get_option('datadir') / 'wayland-sessions'
)
# hikaru reads $sysconfdir/hikaru/hikaru.conf and hikaru-autostart reads
# stasis.rune there, so the sample for the target system takes those names.
if host_machine.system() == 'freebsd'
  hikaru_sample_conf = 'hikaru.freebsd.conf'
  hikaru_sample_idle = 'stasis.freebsd.rune'
else
  hikaru_sample_conf = 'hikaru.conf'
  hikaru_sample_idle = 'stasis.rune'
endif
install_data(
  [
    meson.project_source_root() / 'data' / hikaru_sample_conf,
    meson.project_source_root() / 'data' / hikaru_sample_idle,
    meson.project_source_root() / 'data' / 'stasis.desktop.rune'
  ],
  rename: ['hikaru.conf', 'stasis.rune', 'stasis.desktop.rune'],
  install_dir: get_option('sysconfdir') / 'hikaru'
)
install_data(
  meson.project_source_root() / 'data' / 'mako' / 'config',
  install_dir: get_option('sysconfdir') / 'hikaru' / 'mako'
)
install_data(
  [
    meson.project_source_root() / 'data' / 'scripts' / 'hikaru-screenshot',
    meson.project_source_root() / 'data' / 'scripts' / 'hikaru-autostart',
    meson.project_source_root() / 'data' / 'scripts' / 'hikaru-suspend',
    meson.project_source_root() / 'data' / 'scripts' / 'hikaru-lock',
    meson.project_source_root() / 'data' / 'scripts' / 'hikaru-lock-before-suspend',
    meson.project_source_root() / 'data' / 'scripts' / 'hikaru-ly-session',
    meson.project_source_root() / 'data' / 'scripts' / 'hikaru-menu',
    meson.project_source_root() / 'data' / 'scripts' / 'hikaru-theme',
    meson.project_source_root() / 'data' / 'scripts' / 'hikaru-wallpaper',
    meson.project_source_root() / 'data' / 'scripts' / 'hikaru-outputs'
  ],
  install_dir: get_option('bindir'),
  install_mode: 'rwxr-xr-x'
)
# Session theme read by hikaru-theme, beside bin/ as ../share/hikaru/themes.
# mako's file is also kept there so all four apps come from one directory.
install_data(
  [
    meson.project_source_root() / 'data' / 'themes' / 'foot.ini',
    meson.project_source_root() / 'data' / 'themes' / 'tmux.conf',
    meson.project_source_root() / 'data' / 'themes' / 'gtk.ini',
    meson.project_source_root() / 'data' / 'mako' / 'config'
  ],
  rename: ['foot.ini', 'tmux.conf', 'gtk.ini', 'mako.conf'],
  install_dir: get_option('datadir') / 'hikaru' / 'themes'
)
install_data(
  meson.project_source_root() / 'data' / 'wallpapers' / 'hikaru-main.png',
  install_dir: get_option('datadir') / 'hikaru' / 'wallpapers'
)
install_data(
  [
    meson.project_source_root() / 'data' / 'session' / 'README',
    meson.project_source_root() / 'data' / 'session' / 'hikaru-stasis.service',
    meson.project_source_root() / 'data' / 'session' / 'hikaru-wbg.service',
    meson.project_source_root() / 'data' / 'session' / 'logind-hikaru.conf',
    meson.project_source_root() / 'data' / 'session' / 'tlp-hikaru.conf',
    meson.project_source_root() / 'data' / 'session' / 'greetd-hikaru.toml',
    meson.project_source_root() / 'data' / 'session' / 'hikaru-uwsm.desktop'
  ],
  install_dir: get_option('datadir') / 'hikaru' / 'session'
)
# Lock before suspend: found by /etc/rc.suspend, disabled until
# hikaru_lock_enable=YES. Other systems get only the check that it is a shell
# script (tests).
hikaru_lock_rc = configure_file(
  input: meson.project_source_root() / 'data' / 'freebsd' / 'hikaru_lock.in',
  output: 'hikaru_lock',
  configuration: { 'bindir': get_option('prefix') / get_option('bindir') }
)
if host_machine.system() == 'freebsd'
  install_data(hikaru_lock_rc,
    install_dir: get_option('sysconfdir') / 'rc.d',
    install_mode: 'rwxr-xr-x')
endif
install_man(
  meson.project_source_root() / 'data' / 'man' / 'hikaru.1',
  meson.project_source_root() / 'data' / 'man' / 'hikaructl.1',
  meson.project_source_root() / 'data' / 'man' / 'hikaru.conf.5'
)
