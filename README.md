# Blacksmith NVIDIA DLSS / Streamline Patron (`frumplethrall/Blacksmith.dlss.patron`)

[![Latest Release](https://img.shields.io/github/v/release/frumplethrall/Blacksmith.dlss.patron?display_name=tag&label=Release)](https://github.com/frumplethrall/Blacksmith.dlss.patron/releases/latest)

**Blacksmith NVIDIA DLSS / Streamline Patron (`dlss.patron`)** translates NVIDIA NGX / DLSS and Streamline upscaling, denoising, and frame-generation calls directly onto Apple Silicon **MetalFX** through [Blacksmith Forge](https://github.com/frumplethrall/Blacksmith.forge)—enabling titles with built-in DLSS or Streamline support to run native MetalFX temporal upscaling and frame interpolation on macOS.

Built strictly against the [Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk) as a clean-room ABI translation layer, `dlss.patron` bundles ARM64EC and x64 Wine guest shims (`_nvngx.dll`, its DLSS aliases, and `sl.interposer.dll`) that stage atomically into a game prefix at launch and unwind cleanly on exit.

- **Capabilities Provided:** `polish.dlss`, `guest.rpc.dlss`
- **Dependencies:** Standalone (requires no other Patron)
- **License:** [MIT License](LICENSE)

---

## How It Works

```mermaid
flowchart LR
    Game["Windows Game with DLSS / Streamline\n(_nvngx.dll · nvngx_dlss*.dll · sl.interposer.dll)"]
    Ing["Shopkeep Ingress\n(Guest DLSS Channel & Vulkan Interop)"]
    DLSS["dlss.patron (MH_BUNDLE)\nNGX / Streamline Translation · Jitter & Sharpening"]
    Forge["Blacksmith Forge\nCore Polish Config & Anvil GPU Timeline"]
    MFX["Apple Silicon MetalFX\n(Temporal Upscaling & Frame Interpolation)"]

    Game --> Ing
    Ing --> DLSS
    DLSS --> Forge
    Forge --> MFX
```

- **Timeline-Locked Execution:** Configures MetalFX scalers through Forge's polish doorway and schedules every upscale and frame-interpolation pass onto Anvil's GPU timeline so resource barriers stay synchronized with surrounding render passes.
- **Atomic Prefix Staging:** Stages the guest NGX/Streamline shims and root verification metadata automatically at game launch and reverts the prefix cleanly on process exit.
- **Clean-Room Implementation:** Contains zero proprietary NVIDIA SDK source code or binaries—implementing only the public guest ABI boundary over Blacksmith's Wine Patron bridge.

---

## Installing (Players)

- **Recommended (1-Click):** Open [Blacksmith](https://github.com/frumplethrall/Blacksmith) → **03 PATRONS** → install **NVIDIA DLSS / Streamline Patron**.
- **Manual:** Download `dlss.patron.zip` from [Releases](https://github.com/frumplethrall/Blacksmith.dlss.patron/releases), unzip `dlss.patron`, and drop it into `~/Library/Application Support/Blacksmith/Patrons/`.

---

## Building, Auditing & Testing (Developers)

Built strictly against an installed **[Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk)** (`BLACKSMITH_SDK`, default `~/Library/Application Support/Blacksmith/SDK`) + `llvm-mingw`:

```sh
make          # build signed build/dlss.patron (MH_BUNDLE + Wine PE DLLs + NGX cert)
make audit    # verify MH_BUNDLE, 1 export, 0 frameworks, 0 globals, PE DLLs, deep codesign
make test     # run DLSS / Streamline -> MetalFX GPU tests (MTL_DEBUG_LAYER=1)
make release  # stage verified Release Build/Patrons/dlss.patron
make install  # install into ~/Library/Application Support/Blacksmith/Patrons/
```

---

## Valid Source & Releases

Ships a verified `blacksmith-source.json` (`kind = "patron"`) stamped with live SHA-256 checksums on every GitHub Release for one-click updates in Blacksmith.
