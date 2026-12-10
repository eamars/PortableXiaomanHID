# Development plans

This folder holds the firmware's architecture decision records (ADRs): what was decided, why, and plans not yet built. It is not the authority for current behaviour; that lives in the source and `sdkconfig.defaults*`.

Status: **Draft**, being discussed, not approved. **Decided**, approved and not built. **Open**, partly built, with the part under "Left" still to do. **Built**, built, flashed and verified on the device, nothing left. **Stopped**, tried or measured and given up, with the reason in its README.

How an ADR is written: in plain words. What we want, the owner's direction, what we know (measured facts, checked in the code), what we will do and why, and how the device shows it works; `progress.md` records what was built and measured. Work on an ADR starts when the owner approves it, and one ADR is open at a time. An ADR is closed (Built, in its README, its progress and this index) in its own branch before its PR is opened.

| ADR | Title | Status | Left |
|---|---|---|---|
| [ADR-001](ADR-001-xiaoman-face/README.md) | Xiaoman's face: the look, and how the board draws it | Open | The owner's look at the first build (Xiaoman, landscape); portrait; Chinese in the bubble; burn-in |
