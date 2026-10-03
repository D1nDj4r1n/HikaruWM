project(
  'Hikaru',
  'c',
  version: '0.1.0',
  default_options: ['warning_level=2', 'c_std=c11']
)

# glibc exposes POSIX 2008 and XSI interfaces only when asked. The BSD libcs
# expose them by default, and asking hides their own extensions instead
# (accept4, SOCK_CLOEXEC, MSG_NOSIGNAL, getpeereid), so the BSDs get none.
if host_machine.system() in ['freebsd', 'dragonfly', 'netbsd', 'openbsd']
  posix_args = []
  xopen_args = []
else
  posix_args = ['-D_POSIX_C_SOURCE=200809L']
  xopen_args = ['-D_XOPEN_SOURCE=700']
endif

subdir('src')
subdir('tests')
