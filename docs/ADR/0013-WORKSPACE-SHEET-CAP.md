# Workspace and Sheet Cap

Date: 2026-09-27
Status: Accepted for the current implementation, not a hardware certification.

## Context

The keyboard exposes one digit per context. The previous ceiling was eight
workspaces and nine sheets on each workspace, while the sample only named
four workspaces: `default`, `development`, `research`, and `communication`.
`research` is the browser and documentation context in that convention. Sheets
stay inside a workspace. They are not extra workspaces.

A solo keyboard session does not need a seventh digit. Eight workspaces times
nine sheets also no longer fit a small fixed table once the per-context cap
is explicit.

## Decision

- `HIKARU_MAX_WORKSPACES` is 6.
- `HIKARU_MAX_SHEETS_PER_WORKSPACE` is 6.
- `HIKARU_MAX_SHEETS` is 36, the product of those two caps.
- `hikaru_state_add_sheet` refuses a seventh sheet on a workspace.
  `hikaru_state_ensure_sheets` refuses a count above 6 before it adds anything.
- `sheets` accepts 1 through 6. The compiled default and `data/hikaru.conf`
  use 6. A seventh workspace line, `sheets 7`, and `window-rule` `sheet 7`
  reject the file.
- Compiled defaults and the sample bind Super+1..6, Super+Shift+1..6,
  Super+Alt+1..6, and Super+Ctrl+1..6. Sheet mode accepts 1..6. Workspace
  mode accepts 1..6. `hikaructl action sheet` and `workspace` use the same
  bounds.
- The four named workspaces stay. `research` stays the third. Super+Alt+5
  and Super+Alt+6 are bound so two added names are reachable without editing
  the keymap.

## Consequences

Core capacity and config parse coverage is in `tests/test_core_state.c` and
`tests/test_config.c`. Host checks are `gcc -Wall -Wextra -Wpedantic -Werror`.
This environment has no wlroots 0.20, so `hikaructl` was not rebuilt. Status
stays NOT READY.
