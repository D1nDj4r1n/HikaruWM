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
| wlr-output-management | RECOMMENDED | v1 manager; apply/test mapped to Core output transactions | Layout, enable, mode, scale, transform | Output lifetime | Advertised; headless registry test asserts the global; hikaructl disable/enable with a mapped client hits the same Core path; physical layout tools unvalidated |
| wl_seat | REQUIRED | wlroots global; tests bind v5 | Keyboard, pointer, and touch capabilities when devices exist | Input exposes session activity | Headless input protocol test; physical devices unvalidated |
| linux-dmabuf | REQUIRED | Renderer-dependent factory | GPU buffer import | GPU/buffer lifetime boundary | Not exercised by Pixman tests; SHM available |
| xdg-shell | REQUIRED | Global requested at v5; tests bind v3; wlroots implementation | Toplevels, popups, configure, close, wm_capabilities since v5 | Grabs, focus, and client ownership | Multiple toplevels, transients, ungrabbed popups, and a serial-checked popup grab in the input protocol test. `wlr_xdg_toplevel_set_wm_capabilities` is sent only when the toplevel resource is v5+ |
| xdg-decoration | RECOMMENDED | wlroots manager; compositor requests client-side decorations | Client-drawn decorations | Focus and geometry only | Created; `request_mode` is answered with client-side; SSD is intentionally not provided |
| xdg-activation | RECOMMENDED | wlroots manager; `FOCUS_VIEW` on a mapped surface | Focus requests | Focus stealing | Seat-backed tokens must match this seat; tokens with a NULL seat are accepted after wlroots commit validation (invalid serials never reach the handler). Activation is refused while lock is not NORMAL. Protocol client: token without `set_serial`, activate moves `XDG_TOPLEVEL_STATE_ACTIVATED` |
| wl_data_device_manager | REQUIRED | v3 via wlroots | Clipboard and drag/drop | Cross-client data transfer | Clipboard transfer in the input protocol test; DnD starts pointer drags after serial check; drag icons are placed in the scene |
| primary selection | RECOMMENDED | v1 device manager | Selection interoperability | Sensitive cross-client data | Core owner + seat serial path; not a clipboard manager |
| presentation-time | REQUIRED | `wlr_presentation` attached to the scene; compositor startup fails if the global cannot be created | Client presentation feedback | Correct timing and lifecycle | Headless protocol client received presented or discarded feedback |
| viewporter | RECOMMENDED | wlroots viewporter | Viewport crop/scale | Geometry validation | Advertised; protocol client set destination 64×64 |
| fractional-scale | RECOMMENDED | v1 manager; scale notified on commit and view reconcile | Application scaling | Geometry and buffer validation | Notifies output scale; protocol client received preferred-scale ≥120; mixed-scale hardware unvalidated |
| pointer constraints | RECOMMENDED | v1; activate on pointer-focused surface | Pointer lock/confine | Input confinement | Locked constraints skip Core pointer motion and still send relative motion; confined constraints clip motion to the constraint region or surface box |
| relative pointer | RECOMMENDED | v1 manager | Unfiltered motion | Input routing | Relative motion emitted on pointer motion |
| keyboard shortcuts inhibit | RECOMMENDED | v1; inhibitors activated | Client shortcut capture | Shortcut authorization | New inhibitors are activated. Compositor bindings are skipped while the focused surface has an active inhibitor. Protocol client received `active`. Input protocol test: Super+Tab is forwarded to the focused client while inhibited, then consumed again after destroy. `hikaructl input` reports `shortcut_inhibit=` |
| idle notify | RECOMMENDED | v1 notifier | Idle timeouts for external lockers | Session activity | Activity notified on key/pointer/absolute-motion events; protocol client timeout 0 received `idled` |
| idle inhibit | RECOMMENDED | v1 manager | Clients may inhibit idle | Power/lock policy | Mapped inhibitors call `wlr_idle_notifier_v1_set_inhibited`; map/unmap/destroy refresh inhibit. Destroy excludes the dying inhibitor because it is still on the wlroots list during the destroy signal. Inhibitors are ignored while the session is not NORMAL. Protocol client: mapped inhibitor blocks timeout 0; after destroy a new notification receives `idled` |
| text-input | RECOMMENDED | v3 manager | IME plumbing | Sensitive text | Enter/leave follow seat keyboard focus; protocol client received enter. Relayed to input-method-v2; no in-process IME |
| input-method | RECOMMENDED | v2 manager | External IME clients | Sensitive text and keyboard grab | One IM accepted; extras receive `unavailable`. Activate/surrounding/content-type/done follow enabled text-input. IM commit relays preedit/commit/delete. Keyboard grab forwards keys/modifiers instead of compositor bindings. IM popups use a scene subsurface tree |
| tablet | RECOMMENDED | v2 manager | Tablet tools and pads | Input routing | Global advertised; tools attach to the cursor and count toward pointer seat capability; pad objects are created. Hardware tablet events unvalidated |
| pointer-gestures | RECOMMENDED | v1 manager | Swipe/pinch/hold forwarding | Input routing | Cursor gesture events forwarded while unlocked; skipped while locked |
| cursor-shape | RECOMMENDED | v1 | Named cursor requests | Pointer image | Honoured by the input adapter for the focused pointer client after serial check |
| single-pixel buffer | RECOMMENDED | v1 | Tiny buffers | Buffer lifetime | Advertised |
| content-type | RECOMMENDED | v1; Hikaru global | Hint for scanout/video | Hint only | Committed type stored on Core views; `hikaructl views` reports `content=` / `scanout_candidate=`. Session client set `video`. Pixman headless does not scan out |
| security-context | RECOMMENDED | v1 manager plus global filter | Nested client metadata | Sandbox identity | Filter hides session lock, wlr-output-management, input-method, and nested security-context. Not a full sandbox |
| session lock | REQUIRED | `ext-session-lock-v1` via wlroots | Secure locking | Normal clients hidden and unfocused while locking/locked; lock client death while LOCKED stays fail-closed; a later lock client may take over a locked session | Core lock phases plus a headless protocol test for lock/unlock, fail-closed death, replacement unlock, and zero-output LOCKING. Hardware lockers and suspend/resume unvalidated |
| capture / screencopy | CONTROLLED | Not implemented or advertised by Hikaru | Future authorized capture | Sensitive screen contents | `capture_advertised` is rejected by Core validity |
| XWayland integration | OPTIONAL | Isolated adapter when Meson `xwayland` is enabled and wlroots was built with XWayland | Legacy application compatibility | Additional client/isolation boundary | Lazy `wlr_xwayland_create`; fail-soft if the `Xwayland` binary is missing. Dissociate releases managed trees; arrangement/move/resize refused while locked. Native Wayland does not depend on it. No X11 application run is recorded |

No staging protocol is enabled by assumption. Additions must specify actual
versions, authorization, lifecycle, compatibility, tests, and failure behavior
before changing this matrix. See [current evidence](../STATUS/GATES.md).
