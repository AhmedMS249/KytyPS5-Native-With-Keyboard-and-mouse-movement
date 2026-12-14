# GTA VI native mfsr2 on base PS5 graphics

This report covers the isolated branch `integration/pssr-native-selective-20261214` from Neon `5a9c243c`, PPSA38500 01.002.001 on BC-250. It updates the open PSSR question in [the input inventory](helix-pssr-inputs-20261213.md) and [the temporal report](helix-temporal-20261214.md). The opt-in changes a loaded copy of one executable. The default and global SoC model are unchanged. Frame generation and live switching were off throughout.

## What was recovered

I searched the local Kyty repositories and branches, prior worktrees and backups, preserved emulator and native-interop logs and the earlier temporal report and runs. `build/native/hits` and `trace-hits` contain search leads. The history includes the legacy decoder in `651ef73a`, mfsr2 work in `02b17af3`, diagnostics including `e2dce05b` and the bridge in `68c0ce0f`. An ABI catalogue, a debug print in source and a test fixture each fall short of frame evidence.

| Title | Family and evidence |
| --- | --- |
| Demon's Souls PPSA01341 01.007.000 | Legacy PSML r2, NID `94iBp3KvIuI`, 0x160 bytes. `~/demons-upscaler-identifiers-20261108/FINDINGS.md` cites the real capture `_Build/native-interop/demons-1007-test.log`. I recovered the historical account and preserved input contract, but could not locate the original per-frame log. It reports 11_11_10 float output, slot 3 unset, slot 6 unresolved. This evidence stays separate. |
| Astro Bot PPSA21567 01.018 | Legacy r1. The preserved November 7 Stage 2 report describes a fault before dispatch. |
| Ghost of Yōtei PPSA26344 02.002 | mfsr2. The same report records initialization and experimental context work, without a real dispatch. |
| GTA VI PPSA38500 01.002.001 | mfsr2, NID `lrJwpLjKXRc`. The earlier header-based layout and static stores established a candidate. The December 14 runs below contain actual per-frame calls. |

The old `selective-20261213-234830` arm still enabled Trinity, rerouted 40 of 44 references and produced zero PSSR packets. The full `pro-linear-1080-20261213-234939` run froze the machine at 27.27 s, with 3115 MiB available, GTT 9589 MiB and PSI 0, before any packet. No cause was identified. The KFD event allocation message also appeared on successful runs. Neither configuration was repeated.

## Why the first patch missed the renderer

All addresses below are RVAs for the 195555354-byte SELF with SHA-256 `f32c890c6adfd788ef3ec01035498dc3a3f4c6d4a93098e321091de68c078772`. The static scan is in `build/native/psml-verified.txt`. The earlier patch left four comparisons in the PSSR methods intact but redirected their callers to base mode.

1. `KernelIsTrinitySoc` at PLT `8f67550` populates `e0e7650`. The mode 5 object at `b3d2b70` uses vtable `a34c440`. Its support method `62e5ee0` loads module 137 and calls mfsr2 Initialize via `4387530`. Success or already-initialized allows bit 0x10. The availability collector `2afc290` combines it with 0x20 and caches the result at `b3d212c`.
2. The startup comparison at `64b103e` gates the support test at `64b1047`. A false result selects mode 6 at `b3d2db0` even if support exists. `64b137c` selects mode 5 and `64b13a6` invokes its init method. Mode reset `64b09ca`, the getter `2993530` and sizing `2afc165` were also among the 40 redirected sites. The old patch therefore selected TAA before it could call the retained methods.
3. The new loader validates the full SELF, mapped code and startup settings before guest entry. It changes the comparison immediate at 22 reconstruction sites, comprising the four methods, four selectors and 14 inlined predicates paired with the support test. The other 22 references, cache, guard and support-bit computation stay intact. The global Trinity query remains false. The PSML exception is confined to mfsr2. The exact list is in `src/loader/gtaPssr.h`.
4. The Performance pin at `62e6bc5` in vtable +0x58 produces 1920×1080 at `d6fabb0/4`. The original +0x60 method `62e6c50` supplies 3840×2160 post size at `d6ff360/4`, checked against display dimensions. The base pool selector at `3e0fb69` and graph bounds check at `8530d97` stay intact. Runtime evidence shows SoC 0, mask 0x30, mode 5 and 11648 pages of 64 KiB, or 728 MiB.
5. The title creates views in `62e6450`. Shared requirements, direct allocation and creation occur at `62e6006/604c/60a7`, then context requirements, allocation and creation at `62e60ed/6132/6189`. The HLE checks 123 and 32 contiguous 2 MiB blocks, separate aligned ranges, exact kernel allocation ownership and type 11. The title's release method `62e6750` releases context before shared storage. Existing generation, first-frame reset, release checks and failed-frame spatial write remain active. SIGTERM does not exercise a graceful context teardown.
6. `62e69d0` uses the title's 32-phase sequence. `62e6c60` constructs the block at rbp−0xb0. The call at `62e7180` goes through `43875a0`, queries space, reserves commands and invokes the import at `438764a` via `8f68b60`. The title advances the command space on success. Only this call supplies the reconstruction inputs.

## Resource use and synchronization

The standard base launcher plan stayed at 12800 MiB direct and 298 MiB flexible. The base control allocated 12433 MiB. PSML added exactly 246 + 64 MiB. The kernel reported 6507 MiB direct and 6236 MiB automatic for 12743 MiB allocated, with 11720 MiB mapped at first dispatch in capture mode and 11637 MiB in the first seven-image run. The 57 MiB arithmetic remainder includes alignment gaps. Host GTT and available RAM are separate measurements.

The v2 R_PSSR packet uses two previously reserved extension dwords for the diagnostic source serial and unmodified reset. The translator checks graphics ring, unconditional execution, barrier availability, mode, dimensions, format, tile, aliasing and metadata before emitting any work. The original 11_11_10 float standard-256B contract remains separate. GTA supplies an uncompressed RGBA16F render target, so relabelling it R11G11B10F would be incorrect.

CB/DB metadata flushes and full barriers precede typed reads. A pack EOP holds the continuation on the CPU. The FSR call completes before the unpack. Mutually exclusive COND_EXEC flags select a typed RGB copy with alpha zero or the existing current-frame spatial fallback. A second barrier and EOP protect imported output and table lifetimes. No early release, synthetic title request, TAA replacement, or second temporal composite is used. The output check compares 64 RGB pixels against the imported image after writeback. It excludes all-zero results and makes no full-image quality claim.

The independent post-process proof comes from the title's 60×34×1 compute dispatch with 8×8 threads, shader hash `d4ef2e03d45f2260`. Its captured code SHA-256 is `27ffbf932e5ae934151e04423065e5f7e96bd6eb73f7e76a6ba6ab8680091298`. It loads s8–23 from user-data pair 2 and samples RGB through s16–23 eight times. The descriptor at word 8 is the exact 3840×2160 format-71 tile-27 guest output. In the first seven-image run, `passes/window-5.jsonl` marker 9262 for source 213 precedes matching dispatch 9325. The final instrumentation checks the live binding synchronously and records a separate GPU tracker point after the unpredicated title dispatch. The observer never modifies the shader.

## Optional exposure image

The helper and emulator share `upscaler/hlxLayout.h`. KHL1 stays at 216/56 bytes with six descriptors. KHL2 uses 248/64 bytes with a seventh R32F image. The receiver checks the exact seqpacket length including truncation, version, count, layout and flags. Descriptor ownership is collected even on a malformed reply. An older helper rejects the new magic. The existing spatial fallback remains available. KHL2 is restricted to this FSR layout with flags 0x49 and no early submission, automatic exposure or NGX path.

The title gives a 1×1 RGBA32F texel. The bridge reads X through the original descriptor into R32F and independently checks the same frame's four components at the pack EOP. A zero, non-finite or non-replicated value selects fallback and resets history. The first observed startup value was zero. This uses the optional exposure field in the local FidelityFX 2.4 API and the [AMD FSR 4.1.2 exposure contract](https://gpuopen.com/manuals/fsr_sdk/techniques/super-resolution-ml/). Pre-exposure stays separate. The FSR-only build calls the official resource adapters for Vulkan and D3D12. Only Vulkan ran here. No proprietary NGX headers were supplied or emulated. The original dual helper was preserved.

## Builds and bounded runs

Worktree-local evidence lives under `build/native/`. The dependency-aware rebuild uses the prior ninja cache at `db4bfc97` read-only, writes new objects and link products locally and checks their depfiles. The final build started with a clean index and worktree at the code revision below. Development runs used incremental builds before the corresponding commit. Their hashes identify the exact tested executables.

| Revision | Change | Emulator SHA-256 |
| --- | --- | --- |
| `d1deec7b` | Selective loader, PSML checks and capture | `d3db59bf533d333b8cf5a83b27d7048113184dbb7624c623421bb5334cb74e5b` |
| `ff960df0` | Captured native views and sample verification | `9410d7978610ff65ce27cf8e976bea8052f6cff47af3862aeee7c2428736e64f` |
| `222b8ef8` | KHL2 and boundary timing | `c77e0dab0e7b435088c8869d25ac21afbb214c4cdd8c9a66021b02c2502f1b22` |
| `1c53e545` | Projection, title read EOP, scene luminance, scanner and verifier | `31fbc457fa6499db6feeb2273c867dd44585d5e8e6b8485c661eaeca57707743` |

The copied shipped helper shared object was `dc136e30cdad8b4c1dcd0b5e6b71e426e6b252816799a7c0afaceb67875e673f`. The two independent FSR-only builds produced `33058a876ea3c7d550d24e4e2fc04e7972e62167203be99d13a16b4cddf94034`. The Vulkan provider DLL was `1e9d28c3f191ba19b0232027f0d8d3a20a057b0cec5b8dd1ea6d3f523488005c`. The helper reports HLX FSR 4 (4.1.2) and 348.7 MiB. The base-budget control used `6cc0661435956628f9127aaafc3763592eb4f7252fc2927d596f963fb225057e`.

Each run had its own runtime, profile, copied save and neutral pad replay. The wrapper rejected Trinity, disabled live changes and used the base 12800 MiB launcher budget. The launcher dry run is separate from the final environment applied by `common/AppDir-test/extra`. The native arms used `KYTY_GTA_PSSR_BASE=hlx-hdr`, `KYTY_NATIVE_PSSR=hlx-hdr`, `KYTY_UPSCALER=hlx_fsr4`, `KYTY_UPSCALE_PRESET=performance`, `KYTY_FRAMEGEN=off`, memory guard on, no output override and no early release. Diagnostics used `KYTY_PSSR_TRACE=1`, `KYTY_NATIVE_UPSCALER_STALL=1` and per-run logging. KHL2 additionally used `KYTY_PSSR_EXPOSURE=khl2` and the private FSR-only helper. The capture arm used `KYTY_GTA_PSSR_BASE=capture` with PSML probe, native GPU disabled and NULL rendering requested. The host still initialized Vulkan resources. The launcher and scripts are local test artifacts.

The watchdog checked other games, KFD processes, available memory, GTT, busy percentage and full memory PSI. It sampled approximately every 150 ms. Native cutoffs were 1850 MiB minimum available, 11300 MiB maximum GTT or full PSI avg10 above 1.0. Sampling allows threshold overshoot. Each run also had a time limit. There is no protection against a host freeze. The two native Helix development runs ended by SIGTERM when PSI rose. The rings were idle within 16 ms. The signal slot message alone was not diagnostic.

| Directory under `build/native/runs/` | Seconds | Min available MiB | Max GTT MiB | Peak PSI full | Evidence |
| --- | ---: | ---: | ---: | ---: | --- |
| `budget-20261214-092054` | 4.38 | 5887 | 7285 | 0 | Discarded selector check, wrong backend |
| `budget-20261214-092112` | 41.06 | 3022 | 10245 | 0.18 | Base allocation control |
| `capture-20261214-092814` | 28.39 | 1492 | 5236 | 4.03 | Two real CPU calls. Pressure stop, no native output claim |
| `native-20261214-093458` | 32.75 | 3900 | 9625 | 1.05 | Stopped during loading, no packets |
| `native-20261214-093558` | 48.15 | 2282 | 11000 | 1.17 | 366 title calls, 365 packets, 147 startup spatial, 217 successful KHL1 frames with sampled output. Helper GPU median 4.1171 ms |
| `native7-20261214-094241` | 45.52 | 2552 | 10888 | 1.37 | 365 packets, 142 startup spatial, 222 successful KHL2 calls, 221 verified outputs. Median GPU 4.1566 ms, median pack through unpack 5.8580 ms, first-call spike 872.36 ms |
