# Desktop Output Profiles and Idle Without Suspend

Date: 2026-09-27
Status: Accepted for the current implementation, not a hardware certification.

## Context

A laptop panel often exposes portrait as a landscape mode plus a DRM
transform. Hikaru's first modeset keeps that transform. A desktop monitor
turned on its stand does not. The picture stays landscape until configuration,
or a wlr-output-management client, sets transform and position.

Sway's useful behavior here is a persistent per-connector profile: mode,
position, scale, transform, enablement, and a workspace. Hikaru does not import
sway's block syntax, output criteria language, or auto-scale. The profile is
one configuration line. Power off remains Core `powered`, separate from
logical disable.

The laptop idle file suspends after lock and display-off. That is hostile on a
desktop left compiling. The laptop file stays the autostart default.

## Decision

- Add `output NAME ...` to the configuration parser. `NAME` is a connector
  name or `*`. A named profile replaces `*` entirely; fields are not merged.
  The last line for a name replaces that profile. Unspecified fields keep the
  hotplug base (preferred mode, backend transform, valid backend scale) or, on
  reload, the output's current Core configuration.
- `mode WxH` or `mode WxH@Hz` stores refresh as Hz times 1000. Omitted refresh
  is 0, which matches any refresh of that size. Scale is 0.25–8. Transform
  names are `normal`/`0`, `90`, `180`, `270`, `flipped`, `flipped-90`,
  `flipped-180`, and `flipped-270`. Position is `X,Y` in -32768..32767.
- `disable` on a head that has not committed a mode, or a disable that also
  changes mode, scale, refresh, or transform, is two Core commits: the desired
  mode enabled, then the same mode disabled. `hikaru_state_prepare_output`
  rejects a combined disable. The enabled commit can flash. One rejected head
  is logged. Reload does not roll back the text configuration or other heads.
- `workspace NAME` is resolved against live Core names after the mode commit.
  An unknown name is logged and the automatic assignment remains. Two profiles
  may name one workspace; views of a shared workspace follow the focused output.
- The adapter stores `const struct hikaru_config *` set after init and before
  `wlr_backend_start`. Reload applies profiles before shell reconciliation.
- Install `data/stasis.desktop.rune` beside `stasis.rune`. It locks at 300 s
  and blanks 300 s later. It has no suspend step. Autostart still prefers
  `HIKARU_STASIS_CONF`, then the user `stasis.rune`, then `/etc/hikaru/stasis.rune`.
  A desktop copies the desktop file onto that path. The laptop file still
  suspends.
- Volume keys spawn `wpctl` against `@DEFAULT_AUDIO_SINK@`. Brightness command
  indexes stay 3 and 4. Missing `wpctl` is logged and is not fatal.
- No panel, portal, or auto-DPI. An optional `serial` token matches the
  panel's EDID serial ahead of the connector name (ADR 0010). Connector names
  can still change across boots when the serial is absent. This is not a
  daily-driver certification.

## Consequences

- A rotated desktop monitor is upright only after a profile, or an output
  manager, sets the transform. Headless Core tests cover parse, overlay,
  wildcard replacement, and the two-step disable. They do not drive a panel.
- Logical disable of a new head is not atomic with the first modeset.
- Gate 8 stays IN PROGRESS. Physical hotplug, portrait stands, and desktop
  idle remain unvalidated.
