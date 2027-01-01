# XWayland Selection Ownership Without Native Focus

Date: 2026-09-14
Status: Accepted for the current implementation, not a release certification.

## Context

Native `wl_data_device.set_selection` and `zwp_primary_selection_device_v1.set_selection`
are authorized only for the focused seat client with a valid serial while the
session is NORMAL. wlroots 0.20 XWM does not use that path:

- Clipboard: `wlr_seat_request_set_selection(seat, NULL, source, wl_display_next_serial())`
  after TARGETS conversion, or a serial issued to the XWayland `wl_client`.
- Primary: `wlr_seat_set_primary_selection` is called directly, bypassing
  `request_set_primary_selection`.
- Both X11→Wayland write and Wayland→X11 read through XWM require an XWayland
  surface to be focused (`denying write/read access ... no xwayland surface focused`).
- `wlr_seat_set_selection` and primary-selection-v1 deliver offers only to the
  keyboard-focused client. Keyboard enter (and primary focus-change) send the
  current source. That is Wayland protocol, not a Hikaru extension.

Applying the native focused-serial rule to XWM requests left X11 clipboard
changes refused, so native clients never observed X11 copies after focus return.

## Decision

- Keep native set-selection on the focused seat client, valid serial, and
  NORMAL lock. Unfocused native clients remain refused.
- Add Core `hikaru_state_bridge_selection` / `hikaru_state_bridge_primary_selection`
  for a connected client ID that is not required to hold view focus. Lock and
  unknown client IDs still refuse. Core still stores owner IDs only, never
  payloads. Hikaru is not a clipboard manager.
- Shell authorization: if the serial validates for the focused seat client,
  use the native request path. Else if the serial belongs to the XWayland
  `wl_client` or was never issued to any seat client, bridge to that XWayland
  client. Nested `wlr_seat_set_selection` / same-source requests are ignored
  so XWM CLIPBOARD claims cannot recurse.
- When XWM sets primary directly, `set_primary_selection` records the XWayland
  client as Core owner.
- Do not send clipboard offers to unfocused clients. Do not special-case Ghostty.

## Amendment: one function, and only its own (2026-12-30)

With a clipboard for each jail ([ADR 0032](0032-A-CLIPBOARD-FOR-EACH-JAIL.md))
`hikaru_state_bridge_selection` takes the selection as an argument, and the
adapter's part is in `src/hikaru_clipboard.c`. An X11 program that quits takes
back its own copy: a newer native one used to go with it when both happened at
once. X11 programs share the clipboard of this system with the native ones.

## Consequences

- X11 copy is visible to a native client after that client receives keyboard
  focus, matching ordinary Wayland compositors.
- Bridging still depends on wlroots XWM focus rules: an XWayland window must
  be focused for XWM to read or write the X11 clipboard.
- Primary from X11 updates the seat even though XWM skips the request listener;
  Core ownership is reconciled on the seat signal.
- See [runtime clipboard](../TDR/RUNTIME.md) and [gate evidence](../STATUS/GATES.md).
