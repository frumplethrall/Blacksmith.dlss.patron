# Blacksmith NVIDIA DLSS / Streamline Patron (`frumplethrall/Blacksmith.dlss.patron`)

The **DLSS / Streamline Patron (`dlss.patron`)** translates **NVIDIA DLSS 2 / 3 / 3.5** (`NGX`) and **NVIDIA Streamline** (`sl.interposer.dll`) upscaling and frame-generation calls directly onto Apple Silicon **MetalFX** — letting games with built-in DLSS menus run native Apple MetalFX temporal upscaling and frame interpolation seamlessly on Mac.

- **Patron Version:** `0.2.1.0` (Minimum Blacksmith SDK: `0.4.2.0`, `sdk_abi = 1`)
- **Provides:** `polish.dlss`, `guest.rpc.dlss`
- **Requires:** None (Blacksmith Forge Runtime only)
- **Bundled Wine Payloads:** `_nvngx.dll`, `sl.interposer.dll`, DLL aliases (`nvngx.dll`, `nvngx_dlss.dll`, `nvngx_dlssg.dll`, `nvngx_dlssd.dll`), and Authenticode root cert `bs_ngx_root.json` (`wine_gate = dlss`, `wine_override = native`)
- **Category:** Upscaling & FrameGen *(Optional)*

---

## How `dlss.patron` Works

```mermaid
flowchart LR
    GAME["Windows Game with DLSS / Streamline\n(_nvngx.dll · nvngx_dlss*.dll · sl.interposer.dll)"]
    ING["Shopkeep Ingress\n(guest.rpc.dlss + Vulkan Interop)"]
    DLSS["dlss.patron (MH_BUNDLE)\nNGX/Streamline Translation · Halton Jitter · CAS Arbitration"]
    FG["Blacksmith Forge Doorways\nforge.polish.v1 (Config) · forge.frame.v1 (Anvil Timeline)"]
    MFX["Apple Silicon MetalFX\n(Temporal Upscaling + Frame Interpolation)"]

    GAME --> ING
    ING --> DLSS
    DLSS --> FG
    FG --> MFX
```

- **Strict Timeline Ordering:** Creates and configures MetalFX scalers through `"forge.polish.v1"` and schedules every upscale/frame-interpolation pass through `"forge.frame.v1"` (Anvil) so barriers stay locked to the surrounding render passes.
- **Automatic Prefix Staging & Cleanup:** At game launch, Blacksmith automatically stages `_nvngx.dll`, its `nvngx_dlss*.dll` aliases, `sl.interposer.dll`, and seeds `bs_ngx_root.json` atomically into `system.reg` — unwinding everything cleanly when the game exits.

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
