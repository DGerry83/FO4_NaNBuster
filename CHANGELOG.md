# Changelog

## 0.4.2.0

- Extended `ReflectedLightLogClamp` to the second direct-light exponent-2.2 sequence in exact OG/AE 5836. Three scalar MAX instructions now guard `r9.w`, `r11.x`, and `r10.x` before its LOG triplet, alongside the existing first-sequence clamps. The registry remains at 72 entries with the same five INI keys, hooks, public interfaces, and payload precedence.
- Regenerated all eight OG/AE direct-light payload combinations. Exact DXBC/ASM structure, deterministic generation, D3D11 creation, all four OG/dual build configurations with 32/32 tests each, and required exports pass. The prior 183-file baseline has exactly 16 approved DXBC/include changes and 167 unchanged entries.
- New-capture replay at EID 17742 passes 16/16 checks: negative second-sequence red becomes zero, positive green/blue and the existing first triplet remain exact, `o0` and other output channels are preserved, four valid comparisons are byte-identical, and downstream RT 107 is finite. OG controlled off/on acceptance passed with preserved logs and restored defaults. Nvidia AE behavior and toggle-off log evidence are accepted by explicit user report; no remote logs were retained and no AE failure reproduction is claimed. AMD AE confirmation remains pending, so the dual release remains a prerelease.

## 0.4.1.0

- Extended `ReflectedLightLogClamp` to exact original OG compute 6109 (`cebde5e2-d5fea30b-434b973c-92e0a977`, 7288 bytes), clamping its first direct-light scalar triplet before exponent 2.2. One offline 7372-byte payload brings the development registry to 72 entries without a new INI key or hook.
- Verified exact DXBC/ASM structure, deterministic generation, D3D11 compute creation, all four OG/dual builds with 32/32 tests each, and frame 68873 replacement replay with 13/13 checks: red becomes zero, actual green/blue and other output channels remain exact, four comparisons are byte-identical, and downstream targets are finite.
- Original-archive matching proves the involved shader is vanilla rather than a Community Shaders replacement. OG runtime acceptance passed with the current Community Shaders configuration: disabling reflected-light correction restores the bug and re-enabling removes it, with restored defaults and clean NaNBuster logs. No AE 6109 identity or coverage is claimed. The prior wrong-green replay gate remains recorded as FAIL/KILL and is superseded only by the corrected successor evidence.

## 0.4.0.0

- Added independent default-on `ReflectedLightLogClamp` coverage for exact OG/AE 5641, clamping the second reflected-light dot-product triplet before exponent 2.2 with canonical `max r0.yzw,r0.yyzw,l(0,0,0,0)`.
- Added four offline payloads and four registry mappings, bringing the registry to 59 entries while preserving independent Lambert behavior and all 32 five-fix policy combinations.
- Verified deterministic generation, exact ASM/structure, D3D11 creation, all four OG/dual build configurations with 28/28 tests each, and actual frame 276702 replay: the NaN red channel becomes zero, green/blue/alpha and four valid comparison fragments remain unchanged, and downstream values are finite.
- Extended `ReflectedLightLogClamp` to the earlier direct-light triplet with three scalar in-place MAX instructions. Frame 233560 replay makes earlier red zero, preserves green/blue/alpha and canonical `o1`, keeps four valid comparison fragments byte-identical, and leaves downstream EID 54064 finite.
- Earlier scalar and noncanonical vector candidates failed replay and were rejected. The final canonical payload preserves valid channels and is the only accepted 5641 correction.
- Extended `ReflectedLightLogClamp` to exact OG/AE 5836 with three scalar direct-light clamps and eight offline payloads covering every Lambert/anisotropic/reflected combination. The registry now has 71 entries and preserves all 32 five-fix policies without a new INI key.
- Verified exact ASM/structure, D3D11 creation, all four OG/dual builds with 30/30 tests each, and frame 270063 replay: target red becomes zero, green/blue/alpha and anisotropic `o1` are preserved, four finite comparisons are byte-identical, and downstream EID 58572 is finite.
- Extended `ReflectedLightLogClamp` to exact OG/AE 5764 with canonical `max r0.yzw,r0.yyzw,l(0,0,0,0)` and four direct-only/Lambert-combined payloads. A mistaken all-three-zero gate was rejected; successor frame 264289 replay makes negative red zero while exactly preserving positive green/blue, alpha, `o1`, and four valid comparisons.
- Verified the cumulative candidate on OG and Nvidia AE with expected substitution and independent toggle behavior, ordinary rendering, save/load, and clean logs. The user reports the investigated fog NaN artifacts are gone. AMD AE user confirmation remains pending, so the dual release remains prerelease.

## 0.3.0.0

- Added one dual-runtime DLL for Fallout 4 OG 1.10.163 and AE 1.11.240, with exact-fingerprint pixel and compute hooks for each runtime.
- Added 13 exact AE shader identities and 27 offline-generated payloads through 27 appended registry entries, bringing the registry to 55 entries while preserving every OG identity and payload.
- Verified all 27 originals under all 16 INI policy combinations, deterministic payload generation, exact ASM/structural deltas, D3D11 creation, and all four OG/dual Debug/RelWithDebInfo build configurations with 26/26 tests in each.
- Verified on Nvidia AE: both hooks, all 13 substitutions, independent toggle behavior, ordinary rendering, and save/load with clean logs. AMD AE user confirmation remains pending; any dual release remains prerelease until that evidence exists and its removal is explicitly approved.

## 0.2.5.0

- Added exact-target isotropic specular anti-aliasing for original `f4b2da50-c279fcd9-bd60ba4f-6a804632`, widening the isotropic exponent from fine normal variance to reduce one-pixel glossy-edge strips and downstream bloom.
- Added independent default-on `IsotropicSpecularAA` configuration and one embedded registry entry, bringing the registry to 28 entries while preserving existing fixes and payloads.
- Verified the 7072-byte payload with exact DXBC/ASM tests, D3D11 creation, and RenderDoc replay: the confirmed peak fell from 35.7996788 to 14.8921652 and all sampled outputs remained finite.

## 0.2.4.0

- Expanded the anisotropic upper clamp proactively to all seven exact originals: 5612, 5620, 5617, 5650, 5832, 5836, and compute 6108.
- Preserved valid `[0,1]` lobe values and independent Lambert/anisotropic toggles; the registry now contains 27 entries.
- Verified 5620 replay with the offending base and power reduced to 1 while neighboring fragments remain unchanged.

## 0.2.3.0

- Added exact original compute shader 6108 to the anisotropic clamp and Lambert guard coverage, fixing a separate compute-lighting source of extreme finite HDR values and white-square bloom.
- Preserved independent Lambert and anisotropic toggles with three static payloads for 6108; the registry now contains 17 entries and twelve Lambert decoders.
- Verified compute replay with both offending lobe bases and powers reduced to 1 while valid comparison threads remain unchanged.

## 0.2.2.0

- Added an exact-target upper clamp for the 5612 anisotropic specular lobe, preventing out-of-range values from exploding into extreme finite HDR energy and white-square bloom.
- Added independent default-on `AnisotropicSpecularClamp` configuration. Static Lambert-only, clamp-only, and combined payloads preserve independent toggle behavior without runtime patch chaining.
- Verified corrected DXBC with focused tests, D3D11 creation, and RenderDoc replacement in the white-square capture.

## 0.2.1.0

- Added the uncovered 5836 Lambert decoder variant to the offline guard pipeline and embedded registry.
- Added independent OG compute-shader creation and replay hooks for 6404 with a verified 41-byte fingerprint and `0x90` vtable slot.
- Substitution logs now report the actual shader identity instead of always naming PS49B6A21CI0O1.

## 0.2.0.0

- Added ten offline-validated Lambert decoder guards that project invalid encoded normals into the valid decode disc, preventing a separate NaN-pixel cluster while leaving valid inputs unchanged.
- Added `NaNBuster.ini` with independent default-on `Color0LogClamp` and `LambertDecodeGuard` settings. The ten Lambert guards share one toggle, allowing either scoped fix to be disabled independently after restart.
- Added an immutable eleven-entry shader payload registry and policy-based exact-match selection while preserving the original COLOR0 payload and native creation hook.
- Added install-if-absent configuration staging so repeated development installs preserve user-edited INI files.

## 0.1.0.0

- Fixed OG plugin load failure ("Failed to get the plugin version data singleton"): the OG-only DLL now exports `F4SEPlugin_Version` (name/author/version sourced from CMake metadata) that the pinned CommonLibF4 AV resolves internally during `F4SE::Init`; the build-time export gate now requires that symbol alongside Query/Load.
- Added the OG-focused CommonLibF4 AV/CMake plugin skeleton.
- Added the verified original target DXBC and disassembly as read-only development references.
- Added `docs/Build-and-Compile.md` and `docs/Release.md`: development stages only into the ignored `dist/NaNBuster-dev/`, releases stage into `dist/NaNBuster/`, and local archives live in the ignored root `Releases/`; publication is gated on local ZIP testing and explicit user approval.
- Retired `package/` as an active staging destination (legacy contents preserved untouched).
- Added the offline four-channel DXBC clamp pipeline, deterministic hash regeneration, exact target matching, and embedded corrected payload.
- Added the OG shader-creation hook, original-creation replay, safe fallback behavior, and lifecycle diagnostics.
- Fixed the OG startup crash by reading the D3D output slot only after the displaced original instructions initialize it.
- Verified OG plugin loading, exact-target substitution, save/load, ordinary rendering, and controlled visual A/B removal of the black-square artifact.
