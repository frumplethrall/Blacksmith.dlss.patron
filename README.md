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

## Installation & Build

- **Blacksmith App:** Install and update `dlss.patron` from the **Patrons** tab in [Blacksmith.app](https://github.com/frumplethrall/Blacksmith). Blacksmith verifies the release archive against [`blacksmith-source.json`](blacksmith-source.json) before installing into `~/Library/Application Support/Blacksmith/Patrons/`.
- **Building from Source:** Requires Apple Silicon macOS, an installed [Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk), and `llvm-mingw` for the guest PE shims:
  ```sh
  make          # Build signed dlss.patron (MH_BUNDLE + Wine PE shims)
  make audit    # Verify bundle structure, single export, PE shims, and codesign
  make test     # Run DLSS / Streamline to MetalFX GPU tests (MTL_DEBUG_LAYER=1)
  make install  # Install into ~/Library/Application Support/Blacksmith/Patrons/
  ```

---

## Licensing

- **Blacksmith NVIDIA DLSS / Streamline Patron (`frumplethrall/Blacksmith.dlss.patron`):** [MIT License](LICENSE). Clean-room ABI translation shim bundling zero proprietary NVIDIA SDK code or binaries (public NVIDIA Streamline interface conventions follow the MIT-licensed Streamline ABI). NVIDIA, DLSS, NGX, and Streamline are trademarks of NVIDIA Corporation; this project is independent and unaffiliated.
