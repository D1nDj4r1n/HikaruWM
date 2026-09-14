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
  c_args: ['-D_POSIX_C_SOURCE=200809L', '-UNDEBUG']
)
test('configuration parser', test_config)

test_ipc = executable(
  'test_ipc',
  'test_ipc.c',
  dependencies: hikaru_ipc_dep,
  c_args: ['-UNDEBUG']
)
test('ipc diagnostics', test_ipc)

test_runtime = executable(
  'test_runtime',
  'test_runtime.c',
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
  include_directories: hikaru_inc,
  dependencies: [dependency('wayland-client', version: '>=1.22'), xkb_dep],
  c_args: ['-D_POSIX_C_SOURCE=200809L', '-UNDEBUG']
)

test('headless runtime lifecycle', test_runtime,
  args: [hikaru_runtime], timeout: 30)
test('runtime version', hikaru_runtime, args: ['--version'])
test('runtime help', hikaru_runtime, args: ['--help'])
test('hikaructl version', hikaructl, args: ['--version'])
test('hikaructl help', hikaructl, args: ['--help'])

test_output = executable(
  'test_output',
  'test_output_lifecycle.c',
  dependencies: hikaru_output_dep,
  c_args: ['-UNDEBUG']
)
test('headless output lifecycle', test_output, timeout: 15)

test_input = executable('test_input', 'test_input.c',
  dependencies: hikaru_input_dep, c_args: ['-D_XOPEN_SOURCE=700', '-UNDEBUG'])
test('input and clipboard protocol', test_input, args: [test_runtime], timeout: 30)

test_lock = executable('test_lock', 'test_lock.c',
  session_lock_client_header,
  session_lock_protocol_code,
  c_args: ['-D_POSIX_C_SOURCE=200809L', '-D_XOPEN_SOURCE=700', '-UNDEBUG'],
  dependencies: [dependency('wayland-client', version: '>=1.22')])
test('session lock protocol', test_lock, args: [hikaru_runtime, hikaructl], timeout: 30)

test_session = executable('test_session', 'test_session.c',
  xdg_client_header, xdg_protocol_code,
  content_type_client_header, content_type_client_code,
  security_context_client_header, security_context_protocol_code,
  c_args: ['-D_POSIX_C_SOURCE=200809L', '-D_XOPEN_SOURCE=700', '-UNDEBUG'],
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
  c_args: ['-D_POSIX_C_SOURCE=200809L', '-D_XOPEN_SOURCE=700', '-UNDEBUG'],
  dependencies: [dependency('wayland-client', version: '>=1.22')])
test('application protocol clients', test_protocols, args: [hikaru_runtime], timeout: 30)

test_application = executable('test_application', 'test_application.c',
  c_args: ['-D_POSIX_C_SOURCE=200809L', '-D_XOPEN_SOURCE=700', '-UNDEBUG'])
foot = find_program('foot', required: false)
if foot.found()
  test('foot application lifecycle', test_application,
    args: [hikaru_runtime, '230', foot.full_path(), '--config=/dev/null', '/usr/bin/cat'], timeout: 30)
  test('foot keyboard input', test_input,
    args: ['--application', foot.full_path(), '--config=/dev/null', test_application, '--input-sink'], timeout: 30)
endif
weston_terminal = find_program('weston-terminal', required: false)
if weston_terminal.found()
  test('weston-terminal application lifecycle', test_application,
    args: [hikaru_runtime, '0', weston_terminal.full_path()], timeout: 30)
endif
