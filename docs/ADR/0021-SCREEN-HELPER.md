# Screen inspection in hikaructl, screen changes through hikaru-outputs

Date: 2026-10-04
Status: Accepted for the current implementation, not a hardware certification.

## Context

The owner asked for something to configure the screens and identify them:
horizontal or vertical, refresh rate, and so on.

What existed:

- `hikaructl outputs` listed name, mode size, scale, workspace, logical box,
  and frame counters. Refresh rate and rotation were in Core
  (`refresh_mhz`, `transform`) but not reported; make, model, physical size,
  and the mode list existed only in the `wlr_output`.
- Screens are configured with `output NAME ...` lines. A later line for the
  same name replaces the earlier one entirely (`parse_output_line`), so
  adding a second line loses the first one's words. The CONFIGURATION.md 7.7
  example did exactly that (`output DP-1 mode ... position 0,0`, then
  `output DP-1 workspace research`) and is corrected.
- Reload applies a profile on top of the output's current configuration
  (`hikaru_output_apply_profiles`): a word removed from a line keeps its
  current value until the next start or hotplug.
- A refresh rate in a line must equal the mode's millihertz to pick that mode
  (`mode->refresh == config->refresh_mhz`); `@60` on a 59.951 Hz mode asks
  for a custom mode.
- wmenu takes `-o OUTPUT` (0.1.6 and later manuals) and aborts without a
  keyboard on the seat (`context->keyboard != NULL`, seen on the headless
  backend).

## Decision

- `hikaructl outputs` appends, at the end of each line so that existing
  readers keep working: `refresh=HZ` (three decimals), `transform=` in the
  configuration's words, `orientation=` (`landscape`, `portrait`, `square`:
  the mode after rotation, independent of scale), `adaptive-sync=`,
  `adaptive-sync-supported=`, and `make=`, `model=`, `serial=`,
  `physical=WxHmm` as the monitor reports them. `--redact` hides make,
  model, and serial like names.
- A new read-only `modes` command lists each output's advertised modes
  (size, refresh, preferred, current), at most 256 per output; the reply
  bound is checked at compile time.
- The output adapter copies these values into plain structs
  (`hikaru_output_hardware_info`, `hikaru_output_mode_list`); the IPC module
  does not touch `wlr_output`.
- `hikaru-outputs` (installed in `bin/`) is the user tool: `list` (a table),
  `modes`, `identify` (one wmenu per screen with `-o`, killed after a few
  seconds; errors are shown), `config` (the current state as `output`
  lines), and `set`. `set` merges with the existing line for that name,
  rejects malformed values itself, checks the whole new file with
  `hikaru --check`, keeps a backup, writes through the path (a symlinked
  file stays a symlink), and runs `hikaructl reload`. Relative placement
  (`left-of`, `right-of`, `above`, `below`) fixes both screens' positions,
  normalized so the pair starts at 0,0. It refuses to disable the last
  enabled screen. Removing `mode` or `position` is reported as taking effect
  at the next start.

## Alternatives rejected

- Changing screens at runtime only, through wlr-output-management (as
  wlr-randr or kanshi do): the change is lost at the next login, and Hikaru's
  source of truth for screens is the configuration plus hotplug.
- An IPC command that changes modes or rotation: IPC stays inspection plus a
  few allowed actions; configuration remains a file the user owns and
  `--check` validates.
- Drawing the identification labels in the compositor: a text renderer in
  the compositor for a few seconds of labels; wmenu is already in the
  session.
- Reverting omitted words on reload: it would also revert changes made by
  output-management clients; left as is and documented.

## Consequences

- `tests/test_ipc.c` covers the new fields, redaction, and `modes` without an
  adapter. `tests/test_outputs_helper.sh` runs a headless Hikaru with two
  screens and checks the table, `config`, `modes`, `set` (portrait, scale,
  `left-of`, merge, backup, live result), refused values, a line
  `hikaru --check` rejects, `--dry-run`, the last-screen guard, and the
  first-use copy of the file Hikaru reads.
- `identify` was checked by hand on Hikaru's X11 backend under Xvfb with
  wmenu 0.2.0 (each screen showed its own label). Hikaru unsets `DISPLAY` at
  start, so that run kept it with an `LD_PRELOAD` shim; nothing in Hikaru
  changed for it. wmenu needs a keyboard, which a real session has.
- Not validated: real monitors' make, model, physical size, and mode lists
  (RUN/HARDWARE.md).
