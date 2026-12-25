# Changelog

All notable changes to `lengjing-engine` are documented in this file.

## [0.1.0] - 2026-12-25

### Added

- Native Chromium V8 runtime embedded in CPython (`import LengJingEngine`).
- Isolated `Context` pages with BOM/DOM, events, Cookie Jar, localStorage, sessionStorage and in-memory IndexedDB.
- Deterministic Chrome 156 Windows x64 fingerprint profile with merge/validate APIs.
- `compat_shims` bootstrap: missing Window APIs, CSSStyleDeclaration/getComputedStyle and iframe `contentWindow` semantics.
- WebCrypto support for common digest, HMAC, AES, PBKDF2 and HKDF operations.
- Deterministic Canvas/WebGL/Audio models with profile override support.
- Real Chromium `//net` networking via `real_network=True`: fetch, XHR, cookies, redirects, AbortController/XHR abort, proxy, `ctx.navigate`.
- Dynamic `<script>` loading via `appendChild` / `insertBefore` with `load`/`error`, `document.currentScript` and nested script queueing.
- Background-thread-safe network completion registry and safe teardown of pending XHR/fetch work during Context/Runtime destruction.
- Class-based example suite with full end-to-end response output:
  - Douyin `abogus`
  - JD `h5st` (current live security flow)
  - JD Union `h5st` (real-network automatic flow)
  - BOSS `zp_stoken`
  - NMPA search
  - Customs Ruishu full chain
  - Tax challenge flow
  - Tencent TDC
  - Ouyeel
- M0–M4 regression tests.
- Compatibility shim code generator and local shape probe tools.

### Known limitations

- Lightweight DOM without full CSS layout or complete HTML5 parser.
- Canvas/WebGL/Audio are deterministic models rather than real GPU/DSP rendering.
- HTTP/2, QUIC, WebSocket transport and full CORS/Streams semantics are not implemented yet.
- Windows x64 builds are tied to the target CPython ABI; abi3 packaging is planned for M6.
- Site scripts and risk policies change over time; examples are reference implementations.
