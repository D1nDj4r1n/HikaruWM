# Tests start the real compositor without HIKARU_CONFIG. Keep a developer's
# ~/.config/hikaru and an installed system sample out of them: HOME and the
# system directory point into this build tree, where neither file exists.
add_test_setup('isolated', is_default: true, env: {
  'HOME': meson.current_build_dir(),
  'HIKARU_SYSCONFDIR': meson.current_build_dir() / 'no-sysconfdir',
})

test_core = executable(
  'test_core',
  'test_core_state.c',
  dependencies: hikaru_dep,
  c_args: ['-UNDEBUG']
)

test('core state model', test_core)

test_config = executable(
  'test_config',
  'test_config.c',
  dependencies: hikaru_config_dep,
  c_args: posix_args + ['-UNDEBUG']
)
test('configuration parser', test_config,
  args: [meson.project_source_root() / 'data' / 'hikaru.conf'])

test_ipc = executable(
  'test_ipc',
  'test_ipc.c',
  dependencies: hikaru_ipc_dep,
  c_args: ['-UNDEBUG']
)
test('ipc diagnostics', test_ipc)

test_ipc_transport = executable('test_ipc_transport', 'test_ipc_transport.c',
  dependencies: hikaru_shell_dep, c_args: ['-UNDEBUG'])
test('ipc event loop and transport faults', test_ipc_transport, timeout: 15)

test_runtime = executable(
  'test_runtime',
  'test_runtime.c',
  input_method_client_header, input_method_protocol_code,
  session_lock_client_header, session_lock_protocol_code,
  xdg_client_header,
  xdg_protocol_code,
  shortcuts_inhibit_client_header,
  shortcuts_inhibit_protocol_code,
  pointer_constraints_client_header,
  pointer_constraints_protocol_code,
  relative_pointer_client_header,
  relative_pointer_protocol_code,
  pointer_gestures_client_header,
  pointer_gestures_protocol_code,
  input_method_client_header,
  input_method_protocol_code,
  primary_selection_client_header,
  primary_selection_protocol_code,
  session_lock_client_header,
  session_lock_protocol_code,
  include_directories: hikaru_inc,
  dependencies: [dependency('wayland-client', version: '>=1.22'), xkb_dep],
  c_args: posix_args + ['-UNDEBUG']
)

test('headless runtime lifecycle', test_runtime,
  args: [hikaru_runtime], timeout: 30)
test('runtime version', hikaru_runtime, args: ['--version'])
test('runtime help', hikaru_runtime, args: ['--help'])
test('configuration check', find_program('sh'),
  args: [files('test_check_config.sh'), hikaru_runtime, meson.project_source_root()])
test('hikaructl version', hikaructl, args: ['--version'])
test('hikaructl help', hikaructl, args: ['--help'])

test_ctl_transport = executable('test_ctl_transport', 'test_ctl_transport.c',
  c_args: posix_args + ['-UNDEBUG', '-DHIKARU_VERSION="' + meson.project_version() + '"'])
test('hikaructl transport faults', test_ctl_transport)
test('hikaructl Unix stream replies', find_program('python3'),
  args: [files('test_ctl.py'), hikaructl], timeout: 30)

test_output = executable(
  'test_output',
  'test_output_lifecycle.c',
  dependencies: hikaru_output_dep,
  c_args: ['-UNDEBUG']
)
test('headless output lifecycle', test_output, timeout: 15)

test_output_transactions = executable('test_output_transactions', 'test_output_transactions.c',
  dependencies: hikaru_output_dep,
  c_args: ['-UNDEBUG'])
test('output configuration rollback', test_output_transactions, timeout: 15)

test_processes = executable('test_processes', 'test_processes.c',
  dependencies: hikaru_process_dep, c_args: xopen_args + ['-UNDEBUG'])
test('owned child process lifecycle', test_processes, timeout: 25)
test('spawned application session environment', find_program('python3'),
  args: [files('test_spawn.py'), hikaru_runtime, hikaructl], timeout: 25)

test_activation_client = executable('test_activation_client', 'test_activation_client.c',
  xdg_client_header, xdg_protocol_code,
  activation_client_header, activation_protocol_code,
  c_args: posix_args + ['-UNDEBUG'],
  dependencies: [dependency('wayland-client', version: '>=1.22')])
test('launch token focuses a running client window', find_program('python3'),
  args: [files('test_activation.py'), hikaru_runtime, hikaructl, test_activation_client],
  timeout: 40)

test('sockets of jails in a session', find_program('sh'),
  args: [files('test_jail_session.sh'), hikaru_runtime, hikaructl, test_activation_client], timeout: 60)

test_input = executable('test_input', 'test_input.c',
  dependencies: hikaru_input_dep, c_args: xopen_args + ['-UNDEBUG'])
test('input and clipboard protocol', test_input, args: [test_runtime], timeout: 30)
test('locked IME keyboard and pointer routing', test_input,
  args: ['--lock-isolation', test_runtime], timeout: 30)

test_text = executable('test_text', 'test_text.c', dependencies: hikaru_text_dep,
  c_args: xopen_args + ['-UNDEBUG'])
test('text between programs', test_text, timeout: 30)

# The compositor and its clients in one process: see tests/scene_session.h.
scene_client = static_library('scene_client', 'scene_client.c',
  xdg_client_header, xdg_protocol_code, screencopy_client_header, screencopy_protocol_code,
  session_lock_client_header, session_lock_protocol_code, activation_client_header, activation_protocol_code,
  layer_shell_client_header, layer_shell_protocol_code,
  pointer_constraints_client_header, pointer_constraints_protocol_code,
  primary_selection_client_header, primary_selection_protocol_code,
  c_args: xopen_args + ['-UNDEBUG'], dependencies: [dependency('wayland-client', version: '>=1.22')])
software_gpu = static_library('software_gpu', 'software_gpu.c',
  c_args: ['-D_GNU_SOURCE', '-UNDEBUG'], dependencies: hikaru_output_dep)
scene_session = static_library('scene_session', 'scene_session.c',
  c_args: xopen_args + ['-UNDEBUG'], dependencies: hikaru_input_dep, link_with: software_gpu)
scene_dep = declare_dependency(link_with: [scene_client, scene_session],
  dependencies: [hikaru_input_dep, dependency('wayland-client', version: '>=1.22')])
test_pointer_scene = executable('test_pointer_scene', 'test_pointer_scene.c',
  dependencies: scene_dep, c_args: xopen_args + ['-UNDEBUG'])
test('pointer on a changing scene', test_pointer_scene, timeout: 30)
test_lock_input = executable('test_lock_input', 'test_lock_input.c',
  dependencies: scene_dep, c_args: xopen_args + ['-UNDEBUG'])
test('a lock takes the input from open menus and drags', test_lock_input, timeout: 30)
test_open_menu = executable('test_open_menu', 'test_open_menu.c',
  dependencies: scene_dep, c_args: xopen_args + ['-UNDEBUG'])
test('keys and focus over an open menu', test_open_menu, timeout: 30)
test_panels = executable('test_panels', 'test_panels.c',
  dependencies: scene_dep, c_args: xopen_args + ['-UNDEBUG'])
test('windows and panels', test_panels, timeout: 30)
test_jail = executable('test_jail', 'test_jail.c',
  dependencies: scene_dep, c_args: xopen_args + ['-UNDEBUG'])
test('windows from jails', test_jail, timeout: 60)
test_clipboard = executable('test_clipboard', 'test_clipboard.c',
  dependencies: scene_dep, c_args: xopen_args + ['-UNDEBUG'])
test('a clipboard for each place', test_clipboard, timeout: 60)
test_gpu_reset = executable('test_gpu_reset', 'test_gpu_reset.c',
  dependencies: [scene_dep, hikaru_ipc_dep], c_args: xopen_args + ['-UNDEBUG'])
test('a GPU that is reset', test_gpu_reset, timeout: 60)
# The tests above on the renderer that draws on a GPU: see tests/software_gpu.h.
foreach name, program : {
  'pointer on a changing scene': test_pointer_scene,
  'a lock takes the input from open menus and drags': test_lock_input,
  'keys and focus over an open menu': test_open_menu,
  'windows and panels': test_panels,
  'windows from jails': test_jail,
  'a clipboard for each place': test_clipboard,
}
  test(name + ', with OpenGL', program, env: ['HIKARU_TEST_GPU=1'], timeout: 90)
endforeach
# The same stand-in for a GPU, for hikaru itself. Not with the sanitizers of
# the build: it is loaded before their library.
software_gpu_module = shared_module('software_gpu_module', 'software_gpu.c',
  c_args: hikaru_wlroots_args + ['-D_GNU_SOURCE', '-UNDEBUG'], dependencies: [wlroots_dep, wayland_server_dep],
  override_options: ['b_sanitize=none', 'b_lundef=false'])
test('a GPU that is reset under hikaru', find_program('sh'),
  args: [files('test_gpu_session.sh'), hikaru_runtime, hikaructl, software_gpu_module], timeout: 60)

capture_probe = executable('capture_probe', 'capture_probe.c', screencopy_client_header, screencopy_protocol_code,
  c_args: xopen_args + ['-UNDEBUG'], dependencies: [dependency('wayland-client', version: '>=1.22')])
test_capture = executable('test_capture', 'test_capture.c',
  dependencies: hikaru_input_dep, c_args: xopen_args + ['-UNDEBUG'])
test('who may copy the screen', test_capture, args: [capture_probe], timeout: 30)

test_lock = executable('test_lock', 'test_lock.c',
  session_lock_client_header,
  session_lock_protocol_code,
  c_args: posix_args + xopen_args + ['-UNDEBUG'],
  dependencies: [dependency('wayland-client', version: '>=1.22')])
test('session lock protocol', test_lock, args: [hikaru_runtime, hikaructl], timeout: 30)
foreach mode : ['lifecycle', 'takeover', 'hung', 'missing']
  test('lock and its locker, ' + mode, find_program('sh'),
    args: [files('test_idle_lock.sh'), mode, hikaru_runtime, hikaructl, test_lock], timeout: 60)
endforeach

test_logind = executable('test_logind', 'test_logind.c',
  dependencies: hikaru_logind_dep, c_args: ['-UNDEBUG'])
test('logind adapter lifecycle', test_logind, timeout: 10)

test_lock_presentation = executable('test_lock_presentation', 'test_lock_presentation.c',
  dependencies: hikaru_shell_dep, c_args: posix_args + ['-UNDEBUG'])
test('protected lock presentation', test_lock_presentation, args: [test_lock], timeout: 15)

test_layer_client = executable('test_layer_client', 'test_layer_client.c',
  layer_shell_client_header, layer_shell_protocol_code, xdg_client_header, xdg_protocol_code,
  c_args: posix_args + ['-UNDEBUG'],
  dependencies: [dependency('wayland-client', version: '>=1.22')])
test_layer_lifecycle = executable('test_layer_lifecycle', 'test_layer_lifecycle.c',
  dependencies: hikaru_shell_dep, c_args: posix_args + ['-UNDEBUG'])
test('layer surfaces follow lock and outputs', test_layer_lifecycle, args: [test_layer_client], timeout: 20)

test_session = executable('test_session', 'test_session.c',
  xdg_client_header, xdg_protocol_code,
  content_type_client_header, content_type_client_code,
  security_context_client_header, security_context_protocol_code,
  c_args: posix_args + xopen_args + ['-UNDEBUG'],
  dependencies: [dependency('wayland-client', version: '>=1.22')])
test('session diagnostics and security context', test_session, args: [hikaru_runtime, hikaructl], timeout: 50)

test_protocols = executable('test_protocols', 'test_protocols.c',
  xdg_client_header, xdg_protocol_code,
  decoration_client_header, decoration_protocol_code,
  fractional_client_header, fractional_protocol_code,
  presentation_client_header, presentation_protocol_code,
  text_input_client_header, text_input_protocol_code,
  idle_notify_client_header, idle_notify_protocol_code,
  viewporter_client_header, viewporter_protocol_code,
  idle_inhibit_client_header, idle_inhibit_protocol_code,
  shortcuts_inhibit_client_header, shortcuts_inhibit_protocol_code,
  activation_client_header, activation_protocol_code,
  input_method_client_header, input_method_protocol_code,
  session_lock_client_header, session_lock_protocol_code,
  c_args: posix_args + xopen_args + ['-UNDEBUG'],
  dependencies: [dependency('wayland-client', version: '>=1.22')])
test('application protocol clients', test_protocols, args: [hikaru_runtime, hikaructl], timeout: 30)

test_desktop = executable('test_desktop_tools', 'test_desktop_tools.c',
  layer_shell_client_header, layer_shell_protocol_code,
  screencopy_client_header, screencopy_protocol_code,
  session_lock_client_header, session_lock_protocol_code,
  xdg_protocol_code,
  c_args: posix_args + ['-UNDEBUG'],
  dependencies: [dependency('wayland-client', version: '>=1.22')])
test('layer shell and controlled screencopy', test_desktop, args: [hikaru_runtime], timeout: 30)

test_window_stacking = executable('test_window_stacking', 'test_window_stacking.c',
  screencopy_client_header, screencopy_protocol_code,
  xdg_client_header, xdg_protocol_code,
  c_args: posix_args + ['-UNDEBUG'],
  dependencies: [dependency('wayland-client', version: '>=1.22')])
test('floating above tiles and tiles cut to their box', test_window_stacking,
  args: [hikaru_runtime, hikaructl], timeout: 30)

test('screen helper against a headless session', find_program('sh'),
  args: [
    files('test_outputs_helper.sh'),
    hikaru_runtime,
    hikaructl,
    meson.project_source_root() / 'data/scripts/hikaru-outputs'
  ],
  timeout: 60)
if hikaru_has_bar
  test_bar_model = executable('test_bar_model', 'test_bar_model.c',
    include_directories: hikaru_inc,
    link_with: hikaru_bar_pure,
    c_args: ['-UNDEBUG'])
  test('bar model from Hikaru and tools', test_bar_model)
  test_bar_icons = executable('test_bar_icons', 'test_bar_icons.c',
    include_directories: hikaru_inc,
    link_with: hikaru_bar_pure,
    c_args: ['-UNDEBUG'],
    dependencies: libm_dep)
  test('bar icons', test_bar_icons)
  test_bar_session = executable('test_bar_session', 'test_bar_session.c',
    screencopy_client_header, screencopy_protocol_code,
    layer_shell_client_header, layer_shell_protocol_code,
    xdg_client_header, xdg_protocol_code,
    c_args: posix_args + ['-UNDEBUG'],
    dependencies: [dependency('wayland-client', version: '>=1.22')])
  test('bar on a headless session', test_bar_session,
    args: [hikaru_runtime, hikaructl, hikaru_bar], timeout: 45)
endif

test('session theme helpers', find_program('sh'),
  args: [files('test_themes.sh')])
test('screenshot helper', find_program('sh'),
  args: [files('test_screenshot.sh'), meson.project_source_root() / 'data/scripts/hikaru-screenshot'])
test('suspend refuses an unlocked session', find_program('sh'),
  args: [files('test_suspend.sh'), meson.project_source_root() / 'data/scripts/hikaru-suspend'],
  timeout: 20)
make_socket = executable('make_socket', 'make_socket.c')
test('suspend hook locks every session', find_program('sh'),
  args: [files('test_lock_before_suspend.sh'), meson.project_source_root() / 'data/scripts/hikaru-lock-before-suspend',
    make_socket, hikaru_lock_rc],
  timeout: 30)
test('FreeBSD host check', find_program('sh'),
  args: [files('test_freebsd_check.sh'), meson.project_source_root() / 'scripts/hikaru-freebsd-check', make_socket])
test('checkout installer', find_program('sh'),
  args: [files('test_install.sh')])
test('ly lists hikaru as a wayland session', find_program('sh'),
  args: [
    files('test_ly_session.sh'),
    meson.project_source_root() / 'data/scripts/hikaru-ly-session',
    meson.project_source_root() / 'data/hikaru.desktop'
  ])
test('session lock and idle helpers', find_program('sh'),
  args: [
    files('test_session_helpers.sh'),
    meson.project_source_root() / 'data/scripts/hikaru-lock',
    meson.project_source_root() / 'data/scripts/hikaru-autostart',
    meson.project_source_root() / 'data/stasis.rune',
    meson.project_source_root() / 'data/wallpapers/hikaru-main.png'
  ],
  env: {
    'INVOCATION_ID': '',
    'HIKARU_WALLPAPER': '',
    'HIKARU_STASIS_CONF': '',
    'HIKARU_PGREP_MATCH': '',
  })

test_application = executable('test_application', 'test_application.c',
  c_args: posix_args + xopen_args + ['-UNDEBUG'])
foot = find_program('foot', required: false)
if foot.found()
  # foot needs a monospace font through fontconfig; CI installs DejaVu.
  foot_config = '--config=' + meson.current_source_dir() / 'foot.ini'
  test('foot application lifecycle', test_application,
    args: [hikaru_runtime, '230', foot.full_path(), foot_config, find_program('cat').full_path()],
    timeout: 30)
  test('foot keyboard input', test_input,
    args: ['--application', foot.full_path(), foot_config, test_application, '--input-sink'], timeout: 30)
endif
weston_terminal = find_program('weston-terminal', required: false)
if weston_terminal.found()
  test('weston-terminal application lifecycle', test_application,
    args: [hikaru_runtime, '0', weston_terminal.full_path()], timeout: 30)
endif
weston_fullscreen = find_program('weston-fullscreen', required: false)
if weston_fullscreen.found()
  test('weston-fullscreen application lifecycle', test_application,
    args: [hikaru_runtime, '0', weston_fullscreen.full_path()], timeout: 40)
endif
weston_subsurfaces = find_program('weston-subsurfaces', required: false)
if weston_subsurfaces.found()
  test('weston-subsurfaces application lifecycle', test_application,
    args: [hikaru_runtime, '0', weston_subsurfaces.full_path()], timeout: 40)
endif
weston_simple_egl = find_program('weston-simple-egl', required: false)
if weston_simple_egl.found()
  test('weston-simple-egl application lifecycle', test_application,
    args: [hikaru_runtime, '0', weston_simple_egl.full_path()], timeout: 40)
endif
mousepad = find_program('mousepad', required: false)
if mousepad.found()
  test('mousepad application lifecycle', test_application,
    args: [hikaru_runtime, '0', mousepad.full_path()], timeout: 40)
endif
xfce4_terminal = find_program('xfce4-terminal', required: false)
if xfce4_terminal.found()
  test('xfce4-terminal application lifecycle', test_application,
    args: [hikaru_runtime, '0', xfce4_terminal.full_path(), '--disable-server'], timeout: 40)
endif
xwayland = find_program('Xwayland', required: false)
xeyes = find_program('xeyes', required: false)
# Distribution wlroots/libxcb leak on Xwayland teardown; keep ASan/UB except leak abort.
x11_env = ['LSAN_OPTIONS=detect_leaks=0']
if hikaru_has_xwayland and xwayland.found() and xeyes.found()
  test('xeyes xwayland lifecycle', test_application,
    args: ['--x11', hikaru_runtime, '0', xeyes.full_path()], timeout: 40, env: x11_env)
endif
xterm = find_program('xterm', required: false)
if hikaru_has_xwayland and xwayland.found() and xterm.found()
  test('xterm xwayland lifecycle', test_application,
    args: ['--x11', hikaru_runtime, '0', xterm.full_path(), '-e', 'sleep', '30'], timeout: 40, env: x11_env)
endif
if hikaru_has_xwayland and xwayland.found()
  test_x11_override_client = executable('test_x11_override_client', 'test_x11_override_client.c',
    dependencies: xcb_dep, c_args: ['-UNDEBUG'])
  test('override-redirect X11 window', test_application,
    args: ['--x11', hikaru_runtime, '0', test_x11_override_client], timeout: 40, env: x11_env)
endif
xclip = find_program('xclip', required: false)
if hikaru_has_xwayland and xwayland.found() and xclip.found() and xeyes.found()
  test_x11_clipboard = executable('test_x11_clipboard', 'test_x11_clipboard.c',
    xdg_client_header, xdg_protocol_code,
    primary_selection_client_header, primary_selection_protocol_code,
    dependencies: [hikaru_input_dep, dependency('wayland-client', version: '>=1.22')],
    c_args: xopen_args + ['-UNDEBUG'])
  test('xwayland clipboard bridge', test_x11_clipboard, timeout: 40, env: x11_env)
  test_x11_places = executable('test_x11_places', 'test_x11_places.c',
    dependencies: scene_dep, c_args: xopen_args + ['-UNDEBUG'])
  test('X11 programs and the clipboards of jails', test_x11_places, timeout: 60, env: x11_env)
endif

mandoc = find_program('mandoc', required: false)
if mandoc.found()
  foreach page : ['hikaru.1', 'hikaructl.1', 'hikaru.conf.5', 'hikaru-bar.1']
    test('manual page ' + page, mandoc,
      args: ['-Tlint', '-Wwarning', meson.project_source_root() / 'data' / 'man' / page])
  endforeach
endif

test('soak sampler', find_program('sh'),
  args: [files('test_soak.sh'), hikaru_runtime, hikaructl,
    meson.project_source_root() / 'scripts' / 'hikaru-soak'],
  timeout: 30)
