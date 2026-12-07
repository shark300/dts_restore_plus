# C4 native TrueHD V11 — validated diagnostic baseline

Source reference: `ff4728ab2f76c4ecd1ad2049d58258105bf4fab4`.
Kernel audit source: `49f52c97edb6798c49ad998a846a9de719466b42`.

LG OLED77C47LA, kernel 5.4.268-329.ptl4tv.5, LG SN8Y via eARC. On 2026-12-07 the tester reported Dolby Atmos on the receiver display and audible audio from native Plex TrueHD Direct Play.

The diagnostic package uses the existing C4 configuration overlays, V11 staged MAT plugin, and V10 kernel module. A separate root script validates three matching live HAL audits before enabling the opt-in marker. This is not the generic DTS release payload.

## Artifact manifest (SHA-256)

| Artifact | SHA-256 |
| --- | --- |
| libgstdtsdec.so | `88409d9e30e332287cff0437a91c9e3f03459e107ede6b6dd82fdb83e044656b` |
| earc_route-5.4.ko | `14f9183d571e2be171448ef061640f6229ab5a936614753130858995d6f1f24c` |
| lgroute-control | `e06579deb5f38eb9ebbd1f7a1d61995c0550ffd592c8fc30681a483e2ec1d3be` |
| c4-truehd-native-v11.tar.gz | `410217c17a5bb367cffd8e7d304551c4b85d11ab8bb933cf526d65e5c82be912` |
| c4-truehd-native-v11-log.tar.gz | `d9919cf432c2b738fa0d42903728924d1b415ebdcc035b82baec954012e963b7` |

Both package checksum manifests passed; the packaged plugin and module match the tester's uploaded binaries. Source provenance is supplied by the build workflow, not embedded in the binaries. Artifacts are retained outside Git; stock DTS release binaries are not replaced. Do not commit private LG configuration, firmware or unredacted logs.

## Recorded evidence

- 17:03:48.212: ES lease acquired on ADEC0 before carrier caps.
- 17:03:52.381: MAT output verified (2,7,0,0,0), zero payload.
- 17:04:36.941: V11 MAT payload enabled on ADEC0.
- 17:05:48.114: original MAT output verified restored; disarmed.
- Six completed live audits, all with lease 1, HAL nonpcm=1, rate=192000, channels=8, acmod=2, mode=6, CS0=09000c06, CS2=00000000, clock rate=192000, flag=0, output3 type=3, codec=4, channels=8, rate=192000, acmod=2, flag=0, on=1, edge=1, port=100.
- Kernel log shows lease release and module unload.
- All three before/after original-system file hashes match.

Receiver recognition and audible audio demonstrate functional playback in this test. They do not prove independently measured bit-for-bit equivalence, continuous payload delivery for the full session, seek/resume, track changes, or stock DTS regression coverage.

## Release status

Diagnostic baseline only; no release or installer integration. Do not tag a release from this branch. Preserve the upstream prebuilt-binary release contract and validate any production changes on the actual TV.
