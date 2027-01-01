# Output Power Is Not Logical Disable

Date: 2026-09-22
Status: Accepted for the current implementation, not a hardware certification.

## Context

`zwlr_output_power_manager_v1` and `hikaructl output-power` used the same Core
path as `output-disable` / wlr-output-management enable. Powering a panel off
became `HIKARU_OUTPUT_DISABLED`: geometry disappeared, focus repaired onto
another head, and re-enable could steal a unique workspace. That is the wrong
event. Display power, logical disable, and unplug are distinct.

## Decision

- Core keeps a `powered` flag on each output, default true at detection.
- Display power (`wlopm`, `hikaructl output-power`, the power-manager
  `set_mode` event) toggles `powered` only. The output stays `ACTIVE` or
  `DISABLED` as it was. Workspace, sheet, view, mark, and logical geometry
  stay put.
- Logical enable/disable still uses `hikaru_state_prepare_output` /
  `enabled`. It is refused while locked. Power remains allowed while locked.
- The backend commits `wlr_output` enable as `ACTIVE && powered`. Powered-off
  heads stay in the output layout so they are not treated as unplugged in Core.
- A multi-output power request applies Core first, then backend commits.
  Failure restores already-changed heads. This is not DRM-atomic across heads.
- Lock presentation treats a powered-off output as already blank. A session
  whose remaining heads are all dark may acknowledge lock without waiting for
  a frame on those heads. Since 2026-12-27 the same holds with no head at all
  ([ADR 0028](0028-CONSOLES-AND-RETURNING-OUTPUTS.md)); before, such a
  session stayed LOCKING.

## Consequences

- Re-enabling after logical disable can still claim a unique workspace. Power
  on/off must not.
- wlroots 0.20 has no separate DPMS object. The CRTC is disabled when
  `powered` is false, so `wlr_output.enabled` is false and frame callbacks
  stop. Physical panel-off, lid, and client reactions to a temporary
  `wl_output` global change remain hardware work.
- `hikaructl outputs` reports `enabled=` (Core ACTIVE) and `powered=`
  separately.
