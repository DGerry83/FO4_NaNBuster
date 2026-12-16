# NaNBuster

NaNBuster is a standalone Fallout 4 F4SE plugin that prevents three independent sources of NaN pixels, an anisotropic-specular range failure that can produce white-square bloom artifacts, and valid-normal isotropic specular aliasing that can produce needle-like glossy-edge highlights. It substitutes corrected shader bytecode only for exact original size/hash matches and leaves all other shaders unchanged.

**Current prerelease:** [v0.4.1](https://github.com/DGerry83/FO4_NaNBuster/releases/tag/v0.4.1), supporting Fallout 4 OG 1.10.163 and AE 1.11.240. All five scoped fixes have independent, default-on INI toggles.

**New in 0.4.0:** `ReflectedLightLogClamp` covers exact OG/AE 5641, 5764, and 5836. Both 5641 power sequences and the 5764/5836 direct-light sequences pass deterministic generation, D3D11 creation, all four OG/dual build configurations with 30/30 tests each, and exact capture replay with valid-channel preservation and finite downstream output. The registry has 71 entries covering all Lambert/anisotropic/reflected combinations. OG and Nvidia AE runtime checks confirm expected substitution and toggle behavior, ordinary rendering, and save/load; the user reports the investigated fog NaN artifacts are gone. Earlier failed candidates remain excluded. AMD AE user confirmation remains pending.

**New in 0.4.1:** exact OG compute 6109 receives three direct-light clamps under `ReflectedLightLogClamp`. The payload passes deterministic generation, D3D11 compute creation, all four build configurations with 32/32 tests each, and frame-68873 replay with 13/13 checks. OG runtime acceptance passed with the current Community Shaders configuration, including controlled off/on artifact reproduction and removal; no AE 6109 variant is registered or claimed.

**New in the 0.4.2 release candidate:** exact OG/AE 5836 now receives clamps on both direct-light exponent-2.2 triplets under `ReflectedLightLogClamp`. The registry remains at 72 entries with the same five INI keys and payload precedence. All four build configurations pass 32/32 tests each, and the new capture replay passes 16/16 checks with positive-channel and valid-fragment preservation. OG controlled off/on acceptance passed with preserved logs; Nvidia AE behavior and toggle-off log evidence are accepted by user report, with no retained remote logs. The published 0.4.1 ZIP is unchanged until the 0.4.2 release is published.

**Verification:** AE loading, both hooks, all 13 shader substitutions, independent toggles, ordinary rendering, and save/load are verified on Nvidia. AMD AE user confirmation remains pending, so this dual release remains prerelease until that evidence exists and removal of prerelease status is explicitly approved.

## Requirements

- Windows x64 and Steam Fallout 4 **OG 1.10.163** or **AE 1.11.240**, supported by the v0.4.1 dual prerelease.
- [Fallout 4 Script Extender (F4SE)](https://f4se.silverlock.org/) matching the game.
- [Address Library for F4SE Plugins](https://www.nexusmods.com/fallout4/mods/47327), installed separately. NaNBuster does not package its bin files.

## Installation

Install the release ZIP with MO2 or another mod manager that supports the standard `F4SE/Plugins/` layout, then enable the mod.

For a manual install, extract the archive so `NaNBuster.dll` and `NaNBuster.ini` are placed in Fallout 4's `Data/F4SE/Plugins/` directory. Keep your existing INI when upgrading if you have customized it. Restart Fallout 4 after installing, upgrading, or changing settings.

## Scoped fixes

### COLOR0 logarithm clamp

- Shader: `PS49B6A21CI0O1`
- RenderDoc/DXBC hash: `82f7e159-8db6b7a4-b742fff3-b11324e9`
- Original DXBC size: 1612 bytes

The source-level correction for the corresponding shader is:

```hlsl
float4 col = pow(max(IN.param2, 0.0), 2.2);
```

All four interpolated COLOR0 channels are clamped before the existing logarithm/multiply/exponential sequence. Other instructions and the resource interface are preserved.

### Lambert decode guard

Twelve shaders—ten pixel shaders and two compute shaders—decode normals with `e = sample * 4 - 2`, followed by `f = dot(e,e)` and `sqrt(1 - f/4)`. Values outside the valid disc can otherwise produce NaN. The guard selects `1.999 * rsqrt(f)` only when `f > 4`, scales `e.xy`, and recomputes `f` before the original decode. Valid inputs are unchanged; invalid inputs produce a unit normal within floating-point rounding.

The plugin embeds all corrected DXBC payloads in the DLL. No runtime HLSL compilation or binary rewriting occurs. Malformed data, unexpected versions, unregistered sibling shaders, and third-party replacement shaders pass through unchanged.

### Reflected-light logarithm clamp

- OG pixel shader resource: `5641`, original hash `def41f6e-9dbcf63b-4c43cf22-4eea0bb4`, 2512 bytes
- AE original hash: `8fae50bb-c275fe55-a0b651bd-6b0232cc-00020000`, 2500 bytes
- OG 5764 original hash: `d75dfae6-af7b9aa5-1a0374d8-3d186619`, 2252 bytes
- AE 5764 original hash: `9a38981c-14b2c2d0-83512c06-872c2a92-0c400282`, 2240 bytes
- OG 5836 original hash: `262c37a4-f4966781-271cf8ba-64c06ec1`, 26304 bytes
- AE 5836 original hash: `190e840a-34210f13-e95f808f-6f3f155a-09220202`, 26292 bytes
- OG compute 6109 original hash (added in 0.4.1): `cebde5e2-d5fea30b-434b973c-92e0a977`, 7288 bytes; corrected payload 7372 bytes

The second reflected-light exponent-2.2 sequence clamps all three dot-product channels to zero or above before their logarithms. This prevents a slightly negative finite channel from becoming NaN and propagating through specular lighting, deferred composition, and tonemapping. Nonnegative inputs are unchanged. Static clamp-only and combined payloads preserve independent behavior with the Lambert decoder guard.

The correction was isolated in frame 276702 at `(2259,678)`: EID 56083 evaluated `log(-0.01845487952232361)`, then EIDs 59411 and 72576 propagated the NaN into RT 107 and RT 103. The same key now covers both 5641 power sequences. Exact 5764 uses the canonical `r0.yyzw` vector clamp before its direct-light LOG triplet, preserving positive channels; frame 264289 replay makes negative red zero while leaving positive green/blue and four comparisons unchanged. Exact 5836 clamps both direct-light exponent-2.2 sequences, each with three scalar inputs. Frame 270063 verifies the first sequence; the 0.4.2 candidate adds the second. Its new-capture replay at EID 17742 changes negative red to zero while exactly preserving positive green/blue, the first triplet, `o0`, and four finite comparison fragments, with finite downstream RT 107.

Version 0.4.1 also clamps the first direct-light triplet in original OG compute 6109. Frame 68873 proves the original shader evaluates `log(-0.0060949623584747314)` at EID 21856 and propagates the resulting NaN through deferred composition. Corrected replay makes red zero, preserves actual green/blue and other output channels exactly, leaves four valid comparison threads byte-identical, and produces finite downstream RT 330/103/107/375 values. This is original game shader code, not a Community Shaders replacement. OG runtime acceptance passed with controlled off/on A/B and restored defaults; AE identity evidence remains pending.

### Anisotropic specular clamp

- Pixel shader resources: `5612`, `5620`, `5617`, `5650`, `5832`, and `5836`
- Compute shader resource: `6108`, original hash `be21279d-733505d8-43f98a86-09502d65`, 6588 bytes

The second anisotropic specular lobe is clamped to `[0,1]` before its exponent-125 evaluation. This prevents a non-unit sampled direction from producing extreme finite HDR energy that subsequent downsample and bloom passes spread into white squares. Values already within the valid range are unchanged. Static Lambert-only, clamp-only, and combined payloads preserve independent behavior for the Lambert and anisotropic toggles.

### Isotropic specular anti-aliasing

- Pixel shader hash: `f4b2da50-c279fcd9-bd60ba4f-6a804632`
- Original DXBC size: 6528 bytes
- Corrected DXBC size: 7072 bytes

Fine screen-space normal derivatives estimate local normal variance and widen the isotropic Blinn-Phong exponent where glossy edges change rapidly. The anisotropic branch, existing 15.0 clamp, early-out, resource interface, and nine temporary registers remain unchanged. This addresses valid-normal specular aliasing rather than NaN or out-of-range input; it does not add Lambert decoder coverage.

RenderDoc replay of the exact payload reduced the confirmed shader peak from 35.7996788 to 14.8921652 while allowing a dark shoulder to rise, reducing the one-pixel strip and its downstream bloom rather than globally dimming the image.

## Configuration

`NaNBuster.ini` is installed beside `NaNBuster.dll` under `F4SE/Plugins/` only when no file already exists. Existing user settings are preserved on repeated development installs.

```ini
[Fixes]
Color0LogClamp=true
LambertDecodeGuard=true
AnisotropicSpecularClamp=true
IsotropicSpecularAA=true
ReflectedLightLogClamp=true
```

Each fix defaults to enabled. Set only the problematic fix to `false` to disable it while leaving the other fixes active. `LambertDecodeGuard` controls all twelve Lambert shaders as one fix; `AnisotropicSpecularClamp` controls the seven exact anisotropic originals: 5612, 5620, 5617, 5650, 5832, 5836, and 6108. `IsotropicSpecularAA` controls the exact `f4b2da50...` isotropic anti-aliasing payload independently. `ReflectedLightLogClamp` controls the exact OG/AE 5641 reflected-light and 5764/5836 direct-light clamps independently of the Lambert and anisotropic fixes; version 0.4.1 also includes exact OG compute 6109, and the 0.4.2 development candidate covers both 5836 direct-light sequences under this key. Missing settings and invalid values default to enabled; invalid values also produce a startup warning in the NaNBuster log. Changes require restarting Fallout 4. Substitution logs report the actual shader identity.

## Community Shaders interoperability

Community Shaders was consulted during investigation to compare its Effect shader source and determine whether it addressed or shared the same vertex-color power issue. **No Community Shaders code is used in NaNBuster**, and Community Shaders was not the basis of the main RenderDoc/DXBC investigation.

Community Shaders remains relevant because it can replace the same Effect shader family and is therefore a likely candidate for overlapping behavior or problem reports. NaNBuster does not patch unfamiliar replacement bytecode or force precedence over it.

**Interoperation with Community Shaders:** basic OG 1.10.163 coexistence was tested on 2026-11-26 with the dual-runtime development candidate. The user observed normal shader behavior and no visual issues, and the NaNBuster log confirmed all four fixes, both hooks, expected substitutions, and no errors. Community Shaders version coverage is not exhaustive, and no separate Community Shaders log is required. NaNBuster does not patch unfamiliar replacement bytecode or force precedence over it.

## Investigation and development resources

NaNBuster's implementation and validation used the following community projects and tools:

- **[ShaderEngine](https://www.nexusmods.com/fallout4/mods/102022), [GFXBooster](https://github.com/disi/GFXBooster), and the [F4GFXBoosterShaderDB](https://github.com/disi/F4GFXBoosterShaderDB), by Disi and contributors.** The GFXBooster-produced shader database, linked from ShaderEngine, supplied shader UIDs, hashes, sizes, resource layouts, and package/assembly-hash correlations. These metadata helped identify the original target and prioritize sibling candidates. The database did not supply the DXBC/assembly reference files used for patching. **ShaderEngine and GFXBooster are not required by the shipped DLL, and no code from either project is included.**
- **[RenderDoc](https://renderdoc.org/).** Captures, resource inspection, pixel history, and shader debugging supplied the original DXBC used for offline patching and established both NaN mechanisms. RenderDoc was also used to compare original and corrected rendering behavior. It is a development and diagnostic tool, not a runtime dependency.
- **[Addictol](https://github.com/Dear-Modding-FO4/Addictol).** Its native shader-creation work provided an initial reverse-engineering lead. NaNBuster's hook sites and behavior were independently verified; Addictol is not required.
- **[northaxosky's CommonLibF4 template](https://github.com/northaxosky/commonlibf4-template).** The template informed F4SE entry-point and plugin-structure decisions.
- **F4SE, CommonLibF4 AV, Address Library, {fmt}, and spdlog.** F4SE loads the plugin; CommonLibF4 AV provides the statically linked plugin/relocation framework; Address Library supplies the separately installed runtime relocation data; {fmt} and spdlog support logging.

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for the corresponding credits, distribution distinctions, and reproduced license notices.

## Build

Prerequisites:

- CMake 4.3 or newer (the verified portable copy is 4.4.3; see the commands below).
- Visual Studio 2026 with Desktop development with C++.
- vcpkg with `VCPKG_ROOT` set.
- Git for the CommonLibF4 AV submodule.

From the repository root in Git Bash:

```bash
"C:/Users/Matt/source/repos/TOOLS/cmake-4.4.3/bin/cmake.exe" --preset og-msvc
"C:/Users/Matt/source/repos/TOOLS/cmake-4.4.3/bin/cmake.exe" --build --preset og-msvc-release
"C:/Users/Matt/source/repos/TOOLS/cmake-4.4.3/bin/ctest.exe" --preset og-msvc-release
```

Ordinary development staging goes to the ignored `dist/NaNBuster-dev/` folder (the user-owned MO2 symlink target):

```bash
"C:/Users/Matt/source/repos/TOOLS/cmake-4.4.3/bin/cmake.exe" --install build/og-msvc --config RelWithDebInfo --prefix dist/NaNBuster-dev
```

See `docs/Build-and-Compile.md` for the full build, test, export, and staging guide, and `docs/Release.md` for release staging (`dist/NaNBuster/`), local archives (`Releases/`), and the approval-gated publication procedure.

## Layout

- `src/Core/` — pure DXBC and target-matching logic.
- `src/Application/` — shader-selection use case.
- `src/Infrastructure/` — F4SE, hooking, D3D, payload, and logging adapters.
- `tools/ShaderPatcher/` — offline COLOR0 DXBC generator.
- `tools/LambertShaderPatcher/` — offline Lambert guard generator.
- `tools/IsotropicShaderPatcher/` — offline isotropic specular-AA generator.
- `tools/ShaderTriage/` — offline static shader candidate analysis.
- `tests/` — layer-mirrored tests.
- `references/shaders/PS49B6A21CI0O1/` — read-only original COLOR0 DXBC and disassembly.
- `references/shaders/LambertDecode/` — read-only original Lambert DXBC/disassembly pairs.
- `references/shaders/IsotropicSpecularAA/` — read-only original isotropic DXBC/disassembly.
- `references/shaders/AEShaderVariants/` — read-only original AE variant DXBC inputs.
- `build/shaders/AEShaderVariants/` — generated corrected AE DXBC, disassembly, and embedded include data.
- `assets/config/NaNBuster.ini` — default-on scoped-fix configuration.
- `dist/NaNBuster-dev/` — ignored development staging; the user-owned MO2 symlink target.
- `dist/NaNBuster/` — ignored release staging; recreated only for explicit releases.
- `Releases/` — ignored local ZIP archives and release notes.
- `package/` — legacy staging payload (retired; preserved untouched, never refreshed).
- `build/` — generated intermediates and corrected shader output.
- `.flybywire/` — ignored workflow artifacts.

See `AGENTS.md` for agent onboarding and verification constraints.

## License and acknowledgements

NaNBuster's original source code is licensed under the MIT License; see [LICENSE](LICENSE). Third-party software, reference material, and game shader assets remain the property of their respective authors and owners. Credits and third-party license notices are collected in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
