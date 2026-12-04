# Firmware compatibility

## Distributed targets

Momentum remains the default: `python3 scripts/build.py` writes `dist/pet_chip_reader.fap` for **mntm-012, f7, API 87.1**. `python3 scripts/build.py --firmware unleashed` writes `dist/unleashed/pet_chip_reader.fap` for **unlshd-095, f7, API 88.26**. Each directory has its own manifest, checksums and source/app bundle. Installing either FAP does not flash firmware.

| Input | Exact pin |
| --- | --- |
| Firmware source | [`e1784e7418d8b074e971983ceb6fef0f37e52ae4`](https://github.com/Next-Flip/Momentum-Firmware/tree/e1784e7418d8b074e971983ceb6fef0f37e52ae4) |
| Release | [mntm-012](https://github.com/Next-Flip/Momentum-Firmware/releases/tag/mntm-012) |
| SDK | [`flipper-z-f7-sdk-mntm-012.zip`](https://github.com/Next-Flip/Momentum-Firmware/releases/download/mntm-012/flipper-z-f7-sdk-mntm-012.zip) |
| SDK SHA256 | `c90530c3e0aa7bc4356b8521df20d23d7b4a5435ab58a2530ffb696200408cc2` |
| uFBT | 0.2.6; Python dependencies in `scripts/requirements-build.txt` |
| Compiler toolchain | Flipper generation 39, GCC ARM none-eabi 12.3 |

Unleashed uses the same pinned build tools with these separate inputs:

| Input | Exact pin |
| --- | --- |
| Firmware source | [`9c6327764c18fc8376b5941aa8bde79fe681fe8f`](https://github.com/DarkFlippers/unleashed-firmware/tree/9c6327764c18fc8376b5941aa8bde79fe681fe8f) |
| Release | [unlshd-095](https://github.com/DarkFlippers/unleashed-firmware/releases/tag/unlshd-095) |
| SDK | [`flipper-z-f7-sdk-unlshd-095.zip`](https://github.com/DarkFlippers/unleashed-firmware/releases/download/unlshd-095/flipper-z-f7-sdk-unlshd-095.zip) |
| SDK SHA256 | `9b24f65db6410e2c34fb8ec85038fee579f190269f35a2d6c7d799a25c5d493b` |

The Unleashed build selects firmware Animals `LFRFIDWorkerReadTypeASK134` at 134200 Hz for normal launch, Scan Pet, restart and resume. Momentum retains ASKOnly at 125000 Hz. Native modes remain experimental. The app is read-only: no chip writing or emulation.

The immutable SDK digest is checked before deployment. A release tag alone is not treated as an integrity check. The exact FAP digest is in [the generated manifest](../dist/build-manifest.json) and [SHA256SUMS](../dist/SHA256SUMS), not copied into documentation that can become stale after a rebuild.

## Compatibility evidence

| Firmware | Evidence | Distribution status |
| --- | --- | --- |
| Momentum mntm-012, API 87.1 | Release SDK is the locked build target; strict FAP import checks apply | Target of the packaged FAP; no hardware validation |
| Official 1.5.1, API 88.2 | Original firmware-only app compiled and passed SDK `APPCHK`; the native extension has not been rebuilt against this SDK | Historical source-compatibility evidence only. The Momentum FAP is **not** an API 88 artifact. |
| Momentum development `d3f89dfe2ef6b01839201598e9be1590cba80322`, API 87.1 | Public worker/dictionary exports and decoder inspected | Research evidence, not the pinned release build |
| Official development `be4fb60ebd1a37e6c7217093f7038694196e1723`, API 88.5 | Public worker/dictionary exports inspected | Not compiled or hardware-tested against that development checkout |
| Unleashed unlshd-095, API 88.26, `9c6327764c18fc8376b5941aa8bde79fe681fe8f` | Locked release SDK; exported worker/HAL and ASK134 inspected | Separate first-class build target; new app Animals path needs hardware retesting |

The official release comparison used firmware commit [`9e810dc399e027e48ce07751df72168abbb19065`](https://github.com/flipperdevices/flipperzero-firmware/tree/9e810dc399e027e48ce07751df72168abbb19065) and [official 1.5.1 f7 SDK](https://update.flipperzero.one/builds/firmware/1.5.1/flipper-z-f7-sdk-1.5.1.zip), SHA256 `dfde39df32ba8a9789b26afc1d702579ad8399a1c285770637cfe3287b2e2ffe`. The public release [update index](https://update.flipperzero.one/firmware/directory.json) supplied that digest. That SDK was kept separate from the packaged Momentum build.

The app imports exported public APIs, not private addresses or application structures. The native worker adapts the firmware read pipeline's timing/filtering/validation behavior with attribution; it does not copy or replace the FDX-B decoder. See [SDK exports](sdk_exports.md) and [carrier details](carrier_control.md). FDX-B is selected by descriptor name within the supported table bounds, not by assuming the SDK enum index matches the runtime firmware. Export presence alone does not prove RF performance or binary compatibility across firmware families.

## Why a single FAP is not universal

The FAP embeds its target/API metadata. The loader checks the major API and resolves imported symbols. Official API 88 and Momentum API 87 need different builds even though their public source-level worker interfaces overlap. Future releases may change exports, ABI, protocol rendering or hardware behavior. Matching a major API alone is not a hardware test or a guarantee that every required symbol is present.

The reviewer's “it does compile with Unleashed” describes source compatibility, not proof that an API87 prebuilt FAP loaded unchanged on API88. Building the same source against Unleashed produces an API88 artifact. The old source requested ASKOnly on both firmwares; compiling alone did not select Animals ASK134. Version1.5 selects ASK134 in the Unleashed build. One release can contain both artifacts; separate repositories are unnecessary.

For another firmware, use its exact SDK and strict import checking, keep the output separate, and perform the [hardware acceptance checks](hardware_validation.md). Do not relabel a Momentum FAP as Unleashed or disable loader checks. The build script selects the locked Momentum SDK by default and the locked Unleashed SDK with `--firmware unleashed`; API 87 and API 88 artifacts are not interchangeable.

## Protocol-table compatibility

Momentum development `d3f89dfe` inserted Indala224 before FDX-A/B without changing API 87.1. The release SDK's numeric FDX-B index therefore selects FDX-A on that device. The app now searches the exported descriptor table by the exact names `FDX-B` and `FDX-A` and verifies eleven-byte (FDX-B) or five-byte (FDX-A) data, ASK capability and a nonzero repeat threshold. The search is bounded by the SDK's protocol count; the two supported inspected tables have at least that many entries. This is not a guarantee for arbitrary firmware with a smaller or incompatible table. A missing compatible FDX-B descriptor produces an explicit error instead of starting an unrelated decoder; a missing FDX-A descriptor leaves the app reading FDX-B only, as Help reports.
