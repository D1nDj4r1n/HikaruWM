hikaru_inc = include_directories('.')

hikaru_core = static_library(
  'hikaru_core',
  'hikaru_core.c',
  include_directories: hikaru_inc,
  install: false
)

hikaru_dep = declare_dependency(
  include_directories: hikaru_inc,
  link_with: hikaru_core
)

wayland_server_dep = dependency('wayland-server', version: '>=1.22')
wlroots_dep = dependency('wlroots', version: ['>=0.17', '<0.18'])
pixman_dep = dependency('pixman-1')

hikaru_wlroots_args = ['-DWLR_USE_UNSTABLE', '-D_POSIX_C_SOURCE=200809L']
hikaru_output = static_library(
  'hikaru_output',
  'hikaru_output.c',
  dependencies: [hikaru_dep, wayland_server_dep, wlroots_dep, pixman_dep],
  c_args: hikaru_wlroots_args
)
hikaru_output_dep = declare_dependency(
  link_with: hikaru_output,
  dependencies: [hikaru_dep, wayland_server_dep, wlroots_dep, pixman_dep],
  compile_args: hikaru_wlroots_args
)

wayland_scanner = find_program('wayland-scanner')
wayland_protocols = dependency('wayland-protocols')
xdg_xml = wayland_protocols.get_variable(pkgconfig: 'pkgdatadir') / 'stable/xdg-shell/xdg-shell.xml'
xdg_server_header = custom_target('xdg-shell server header',
  input: xdg_xml, output: 'xdg-shell-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
xdg_client_header = custom_target('xdg-shell client header',
  input: xdg_xml, output: 'xdg-shell-client-protocol.h',
  command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
xdg_protocol_code = custom_target('xdg-shell protocol code',
  input: xdg_xml, output: 'xdg-shell-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

hikaru_shell = static_library('hikaru_shell', 'hikaru_shell.c', xdg_server_header,
  dependencies: hikaru_output_dep)
hikaru_shell_dep = declare_dependency(link_with: hikaru_shell,
  dependencies: hikaru_output_dep, sources: xdg_server_header)

xkb_dep = dependency('xkbcommon')
hikaru_input = static_library('hikaru_input', 'hikaru_input.c',
  dependencies: [hikaru_shell_dep, xkb_dep])
hikaru_input_dep = declare_dependency(link_with: hikaru_input,
  dependencies: [hikaru_shell_dep, xkb_dep])

hikaru_runtime = executable(
  'hikaru',
  'hikaru_runtime.c',
  dependencies: hikaru_input_dep,
  c_args: ['-DHIKARU_VERSION="' + meson.project_version() + '"'],
  install: true
)
