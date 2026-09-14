# Wayland Protocol Matrix

Date: 2026-09-14. Scope: wlroots 0.17 runtime, shell, input, lock, optional XWayland, and output-management adapters.
Requested global versions are distinguished from versions negotiated by tests.
Advertising a global is not the same as complete application acceptance.

| Protocol | Class | Status and version | Reason / compatibility | Security impact | Tests / fallback |
| --- | --- | --- | --- | --- | --- |
| wl_display / wl_registry | CORE | Wayland 1.22 server | Client connections and discovery | Untrusted local protocol traffic; private runtime directory required | Independent connection/roundtrip tests; startup failure exits |
| wl_compositor / wl_surface | CORE | Global requested at v6; tests bind v4; wlroots implementation | Basic surfaces and buffer commits | Untrusted surface/buffer lifetimes | Repeated SHM commits/destruction; managed xdg roles exist |
| wl_subcompositor | REQUIRED | v1 via wlroots | Parent/child surface relationships | Resource ordering and destruction | Nested subsurfaces and popup trees in Core/shell tests |
| wl_shm | CORE | Tests bind v1; renderer initializes global | CPU-backed client buffers | Untrusted shared memory | ARGB8888 import/commit and Pixman output readback |
| wl_output | REQUIRED | Tests bind v4; published only after output acceptance | Mode, scale, transform, and connector discovery | Output lifetime and bounded geometry | Zero/one/two-output client sessions; dynamic headless lifecycle tests |
| xdg-output | RECOMMENDED | wlroots manager on the output layout | Logical output geometry for clients | Geometry consistency | Created with the layout; mixed-scale client acceptance unvalidated |
| wlr-output-management | RECOMMENDED | v1 manager; apply/test mapped to Core output transactions | Layout, enable, mode, scale, transform | Output lifetime | Advertised; headless registry test asserts the global; physical layout tools unvalidated |
| wl_seat | REQUIRED | wlroots global; tests bind v5 | Keyboard, pointer, and touch capabilities when devices exist | Input exposes session activity | Headless input protocol test; physical devices unvalidated |
| linux-dmabuf | REQUIRED | Renderer-dependent factory | GPU buffer import | GPU/buffer lifetime boundary | Not exercised by Pixman tests; SHM available |
| xdg-shell | REQUIRED | Global requested at v5; tests bind v3; wlroots implementation | Toplevels, popups, configure, close, wm_capabilities since v5 | Grabs, focus, and client ownership | Multiple toplevels, transients, ungrabbed popups, and a serial-checked popup grab in the input protocol test. `wlr_xdg_toplevel_set_wm_capabilities` is sent only when the toplevel resource is v5+ |
| xdg-decoration | RECOMMENDED | wlroots manager; compositor requests client-side decorations | Client-drawn decorations | Focus and geometry only | Created; `request_mode` is answered with client-side; SSD is intentionally not provided |
| xdg-activation | RECOMMENDED | wlroots manager; activate only with a seat-backed token | Focus requests | Focus stealing | Token must belong to this seat |
| wl_data_device_manager | REQUIRED | v3 via wlroots | Clipboard and drag/drop | Cross-client data transfer | Clipboard transfer in the input protocol test; DnD starts pointer drags after serial check; drag icons are placed in the scene |
| primary selection | RECOMMENDED | v1 device manager | Selection interoperability | Sensitive cross-client data | Core owner + seat serial path; not a clipboard manager |
| presentation-time | REQUIRED | `wlr_presentation` attached to the scene | Client presentation feedback | Correct timing and lifecycle | Scene presentation hooked; client feedback not separately asserted |
| viewporter | RECOMMENDED | wlroots viewporter | Viewport crop/scale | Geometry validation | Advertised; rendering uses wlroots scene |
| fractional-scale | RECOMMENDED | v1 manager; scale notified on commit and view reconcile | Application scaling | Geometry and buffer validation | Notifies output scale; mixed-scale hardware unvalidated |
| pointer constraints | RECOMMENDED | v1; activate on pointer-focused surface | Pointer lock/confine | Input confinement | Locked constraints skip Core pointer motion and still send relative motion; confined constraints clip motion to the constraint region or surface box |
| relative pointer | RECOMMENDED | v1 manager | Unfiltered motion | Input routing | Relative motion emitted on pointer motion |
| keyboard shortcuts inhibit | RECOMMENDED | v1; inhibitors activated | Client shortcut capture | Shortcut authorization | Compositor bindings skipped while the focused surface inhibits |
| idle notify | RECOMMENDED | v1 notifier | Idle timeouts for external lockers | Session activity | Activity notified on key/pointer events |
| idle inhibit | RECOMMENDED | v1 manager | Clients may inhibit idle | Power/lock policy | Mapped inhibitors call `wlr_idle_notifier_v1_set_inhibited`; inhibitors are ignored while the session is not NORMAL |
| text-input | RECOMMENDED | v3 manager | IME plumbing | Sensitive text | Enter/leave follow seat keyboard focus; no in-process input method |
| pointer-gestures | RECOMMENDED | v1 manager | Swipe/pinch/hold forwarding | Input routing | Cursor gesture events forwarded while unlocked; skipped while locked |
| cursor-shape | RECOMMENDED | v1 | Named cursor requests | Pointer image | Honoured for the focused pointer client after serial check |
| single-pixel buffer | RECOMMENDED | v1 | Tiny buffers | Buffer lifetime | Advertised |
| content-type | RECOMMENDED | v1 | Hint for scanout/video | Hint only | Advertised; no scanout policy change |
| security-context | RECOMMENDED | v1 manager | Nested client metadata | Sandbox identity | Created without a global filter; not a sandbox |
| session lock | REQUIRED | `ext-session-lock-v1` via wlroots | Secure locking | Normal clients hidden and unfocused while locking/locked; lock client death while LOCKED stays fail-closed; a later lock client may take over a locked session | Core lock phases plus a headless protocol test for lock/unlock, fail-closed death, and replacement unlock. Hardware lockers and suspend/resume unvalidated |
| capture / screencopy | CONTROLLED | Not implemented or advertised by Hikaru | Future authorized capture | Sensitive screen contents | `capture_advertised` is rejected by Core validity |
| XWayland integration | OPTIONAL | Isolated adapter when Meson `xwayland` is enabled and wlroots was built with XWayland | Legacy application compatibility | Additional client/isolation boundary | Lazy `wlr_xwayland_create`; fail-soft if the `Xwayland` binary is missing. Native Wayland does not depend on it. No X11 application run is recorded |

No staging protocol is enabled by assumption. Additions must specify actual
versions, authorization, lifecycle, compatibility, tests, and failure behavior
before changing this matrix. See [current evidence](../STATUS/GATES.md).
