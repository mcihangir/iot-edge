# Dependency verification · 16 December 2026

> **20 December 2026 · MCUboot** — [TF-PSA-Crypto and workspace setup](mcuboot/README.md) covers the separate manifest patch. The USB/HAL verifier checks only the original 14 patches.

Keep patches 01–14 in the order given in manifest.json. The payloads are unchanged from the MQTT release. Patches 08 and 12 target hal_stm32. The other twelve target Zephyr. Session cleanup, CID 1 DNS preference and MQTT changes are in the application.

The release check verified all 14 SHA-256 values, parsed the patches with Git and matched the 12 target Git blob IDs after normalizing CRLF. For the eleven Zephyr paths, a temporary fixture used new files from patches, supplied UART source and reversed snapshot changes for common host files. Both HAL patches were applied to the supplied original STM32H5 HCD source. The result also matched the supplied updated HCD file byte for byte after newline normalization.

This covers the manifest paths. Board and Devicetree edits outside the target list still need the original clean dependency trees for full replay. Patches 03–05 remain reconstructed. See [README](README.md) for exact Git export, read-only verification and clean installation. The application handoff is in docs/HANDOFF.md in the full archive.
