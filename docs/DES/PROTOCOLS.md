# Wayland Protocol Matrix

Date: 2026-09-13. Scope: wlroots 0.17 runtime and output adapter.
Requested global versions are distinguished from versions negotiated by tests.
Dependency-provided globals do not establish complete application support.

| Protocol | Class | Status and version | Reason / compatibility | Security impact | Tests / fallback |
| --- | --- | --- | --- | --- | --- |
| wl_display / wl_registry | CORE | Wayland 1.22 server | Client connections and discovery | Untrusted local protocol traffic; private runtime directory required | Independent connection/roundtrip tests; startup failure exits |
| wl_compositor / wl_surface | CORE | Global requested at v6; tests bind v4; wlroots implementation | Basic surfaces and buffer commits | Untrusted surface/buffer lifetimes | Repeated SHM commits/destruction; no managed window policy |
| wl_subcompositor | REQUIRED | v1 via wlroots | Parent/child surface relationships | Resource ordering and destruction | 100 surface pairs per successful client test process; popup semantics absent |
| wl_shm | CORE | Tests bind v1; renderer initializes global | CPU-backed client buffers | Untrusted shared memory | ARGB8888 import/commit and Pixman output readback; no real application acceptance |
| wl_output | REQUIRED | Tests bind v4; published only after output acceptance | Mode, scale, transform, and connector discovery | Output lifetime and bounded geometry | Zero/one/two-output client sessions; dynamic headless lifecycle tests; unsupported outputs not published |
| wl_seat | REQUIRED | wlroots global; tests bind v5 | Seat discovery, name seat0 | Input exposes session activity | Zero capabilities tested; keyboard/pointer unavailable |
| linux-dmabuf | REQUIRED | Renderer-dependent factory; version not certified by this slice | GPU buffer import | GPU/buffer lifetime boundary | Not exercised by Pixman tests; SHM available |
| xdg-shell | REQUIRED | Not implemented; no version advertised | Normal toplevels and popups | Grabs, focus, and client ownership | No window fallback; Ghostty/Firefox acceptance blocked |
| xdg-output | RECOMMENDED | Not implemented | Logical output geometry for clients | Geometry consistency | Core logical geometry exists; client logical-output protocol unvalidated |
| wl_data_device_manager | REQUIRED | Not implemented | Clipboard and drag/drop | Cross-client data transfer | No clipboard service or fallback |
| primary selection | RECOMMENDED | Not implemented | Selection interoperability | Sensitive cross-client data | No selection service |
| presentation-time | REQUIRED | Not implemented | Client presentation feedback | Correct timing and lifecycle | Internal wlroots submission/presentation counters tested; no client feedback protocol |
| explicit synchronization | RECOMMENDED | Not implemented | Buffer/fence safety | GPU lifetime boundary | No explicit-sync guarantee |
| fractional scale / viewporter | RECOMMENDED | Not implemented | Application scaling and viewports | Geometry and buffer validation | Output scale/transform tested; application scaling unvalidated |
| activation / decoration / shortcuts inhibit | RECOMMENDED | Not implemented | Standard application interaction | Focus stealing and shortcut authorization | No managed application path |
| pointer constraints / relative pointer / gestures / tablet | RECOMMENDED | Not implemented | Input compatibility | Input confinement and routing | No input capabilities advertised |
| text input / input method | RECOMMENDED | Not implemented | International text and IME | Sensitive text and input authorization | No text-input service |
| session lock | REQUIRED | Not implemented | Secure locking | Security boundary, must fail closed | No lock guarantee; do not use as a login session |
| capture / screencopy | CONTROLLED | Not implemented or advertised by Hikaru | Future authorized capture | Sensitive screen contents | No capture path or portal implementation |
| XWayland integration | OPTIONAL | Not implemented | Legacy application compatibility | Additional client/isolation boundary | Wayland runtime has no XWayland dependency |

No staging protocol is enabled by assumption. Additions must specify actual
versions, authorization, lifecycle, compatibility, tests, and failure behavior
before changing this matrix. See [current evidence](../STATUS/GATES.md).