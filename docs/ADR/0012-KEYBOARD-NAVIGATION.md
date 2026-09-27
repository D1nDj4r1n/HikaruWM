# Keyboard Navigation: Urgent, Back, and Output Focus

Date: 2026-09-27
Status: Accepted for the current implementation, not a hardware certification.

## Context

Background maps and NULL-seat activation set urgent and leave the keyboard
where it is. There was no key that followed that view. Workspace and view
changes also had no back target, and the only output chord moved the focused
view onto the other screen.

## Decision

- `focus_return_id` stores the view id left by a successful focus change.
  `-1` means unset. Destroying that view clears it. `focus-back` focuses it
  again, following its workspace and sheet, including when that workspace is
  already on another output. A minimized view is unminimized. A stashed or
  group-hidden view is left alone and the action fails. Pressing it again
  returns to the view just left.
- `workspace_return_index` stores the workspace left by a workspace change.
  `workspace-back` uses the existing workspace switch, so the sheet is that
  workspace's last sheet. Pressing it again returns.
- `focus-urgent` selects the next mapped urgent view after the keyboard,
  wrapping through the view list. It skips scratchpad-stashed and group-hidden
  views. Focusing clears urgent. A minimized urgent view is unminimized. With
  no eligible view the action fails. The view stays on its workspace. When
  that workspace is already shown, focus moves to that output. Otherwise the
  focused output takes the workspace.
- `focus-output-next` and `focus-output-previous` focus the neighboring
  enabled output. Views stay on their workspaces. One enabled output fails
  the action.
- Reassigning an output repairs focus before the target view is selected.
  The stored back target remains the view and workspace the jump left.
- Lock other than NORMAL refuses these actions. Compiled defaults and
  `data/hikaru.conf` bind Super+u, Super+grave, Super+Shift+grave,
  Super+Shift+asciitilde, Super+Ctrl+bracketright, and
  Super+Ctrl+bracketleft. IPC `action` accepts the same names. `hikaructl
  focus` reports `back` and `workspace_back`.

## Non-goals

No focus-follows-mouse, no keyboard move mode, and no new workspace created
to hold a jumped view. Firefox screen sharing stays out.

## Consequences

Core coverage is `tests/test_keyboard_navigation` in `tests/test_core_state.c`.
Binding coverage is `tests/test_config.c`. Those host checks are
`gcc -Wall -Wextra -Wpedantic -Werror` only. This environment has no
wlroots 0.20, so the shell, input, and `hikaructl` binaries were not rebuilt.
Status stays NOT READY.
