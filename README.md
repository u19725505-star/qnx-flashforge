<div align="center">

<img src="docs/flashforge-header.svg" alt="FlashForge — QNX 8.0 power-loss laboratory" width="100%">

# ⚡ FlashForge

### A fault-injectable virtual NOR flash laboratory for QNX 8.0

**Cut the power. Replay the failure. Prove the recovery.**

[🚀 Launch the Interactive Walkthrough](https://u19725505-star.github.io/qnx-flashforge/) · [📖 Technical Tutorial](https://u19725505-star.github.io/qnx-flashforge/figures/tutorial.html) · [🧭 Architecture](docs/ARCHITECTURE.md) · [🛠 Build & Test](docs/BUILD_AND_TEST.md)

[![QNX 8.0](https://img.shields.io/badge/Platform-QNX%208.0-00b8d9?style=for-the-badge)](https://qnx.software/en/developers/get-started/qnx-everywhere)
[![Language](https://img.shields.io/badge/Language-C-00599C?style=for-the-badge&logo=c)](https://en.cppreference.com/w/c)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg?style=for-the-badge)](LICENSE)
[![QNX Global Hackathon](https://img.shields.io/badge/QNX-Global%20Hackathon%202026-6d5dfc?style=for-the-badge)](https://qnx.devpost.com/)

</div>

---

## The idea in 30 seconds

A power failure during a flash write can leave a record partially programmed. A checksum alone does not necessarily make recovery safe: if software reuses a slot that was only partly written, the next write can compound the damage.

**FlashForge makes that failure reproducible.** It implements a virtual NOR flash device behind a QNX 8.0 resource manager, then exposes controls for deterministic power cuts, torn writes, bit faults, wear limits, and timing/concurrency experiments. Test programs can replay the same failure conditions and compare recovery strategies.

This is an engineering test bench and teaching lab—not a physical flash controller, not a hardware qualification suite, and not a claim that simulated timings equal a commercial NOR part.

## 🎬 Judge fast path

| Time | Open this | What to look for |
|---|---|---|
| 0:00 | [Interactive walkthrough](https://u19725505-star.github.io/qnx-flashforge/) | Start screen, animated chip, narrated problem statement |
| 0:30 | [System architecture](docs/ARCHITECTURE.md) | QNX resource manager → chip abstraction → portable NOR core |
| 1:00 | [Power-cut campaign](https://u19725505-star.github.io/qnx-flashforge/walkthrough.html) | Three record-store designs under repeatable torn writes |
| 1:45 | [Real-time experiments](docs/figures/realtime_latency.png) | Blocking erase versus erase-suspend read latency |
| 2:15 | [Source and build script](build.sh) | QNX-targeted `qcc` build and test executables |
| Deep dive | [Full technical tutorial](https://u19725505-star.github.io/qnx-flashforge/figures/tutorial.html) | Methodology, figures, experiments, and implementation details |

> **Demo-video note for the Devpost submission:** The interactive walkthrough is approximately four minutes. The official QNX hackathon asks for a public YouTube demonstration under three minutes, showing the project functioning on its target. This walkthrough is a judge-facing companion, not a substitute for that required short video. Add the final YouTube URL to the Devpost submission once recorded and published.

## Why this problem matters

Embedded systems often need to preserve configuration, event logs, calibration data, firmware metadata, and other state across unexpected power loss. A write that is interrupted between program operations can expose assumptions that ordinary happy-path testing never exercises.

FlashForge gives developers a controlled way to ask:

- What if power disappears during a page program?
- Can the same torn operation be reproduced from a seed?
- Does a record format distinguish erased, complete, and damaged slots?
- Does recovery accidentally overwrite a slot whose bits are already partially programmed?
- What happens to read latency when an erase operation is in progress?
- How do synchronization and priority-inheritance choices affect contention in this model?

The point is not to predict every physical failure mode. It is to make software recovery logic observable, testable, and discussable before it is trusted in a product.

## ⚙️ What is implemented

### 1. QNX resource-manager integration

The QNX-specific entry point is `src/flashforged.c`. It registers the virtual device at:

```text
/dev/spinor0
```

It handles resource-manager read/write requests and device-control commands. The public command and data contract is in [`include/ff_ioctl.h`](include/ff_ioctl.h).

### 2. NOR flash model

The portable core in `src/ff_core.h` models:

- 1 MiB virtual flash capacity
- 4 KiB erase sectors (256 sectors)
- 256-byte program pages
- NOR programming semantics: programming clears bits (1 → 0); erase restores bits (0 → 1)
- Operation counters and per-sector erase counts

These are the model's configured geometry and semantics—not a statement about every NOR device.

### 3. Deterministic fault injection

The core supports seeded interrupted operations and controls for:

- Power-cut scheduling and power restoration
- Torn program/erase effects
- Stuck-at bits and explicit bit flips
- Configurable erase-wear limits
- Fault reset/clear and operation statistics

The seed and operation sequence make a failure scenario repeatable for debugging and comparison.

### 4. Timing and concurrency experiments

The chip abstraction in `src/ff_chip.h` demonstrates:

- Instant mode
- Blocking erase mode
- Erase-suspend-style mode
- Shared-chip synchronization
- A priority-inheritance mutex option

The configured erase and suspend delays are simulation parameters. They are useful for controlled comparisons, not physical-device timing guarantees or hard real-time certification.

### 5. Recovery and workload experiments

The `tests/` directory includes programs for:

- Basic device behavior
- Fault-control behavior
- Repeated power-cut campaigns and record recovery
- Read-latency experiments during erase
- Priority-inversion demonstrations
- Garbage-collection ordering
- Wear campaigns

The interactive walkthrough and notebook present the experiment narratives and result visualizations. Review the source, run configuration, and logs before treating any plotted value as an independently reproduced result.

## 📊 The experiment that motivates FlashForge

The walkthrough presents a three-way comparison of record-store recovery strategies:

| Strategy | Recovery rule | Failure mode under test |
|---|---|---|
| A — Naive | Treat a non-erased first field as valid | Can accept corrupt records |
| B — CRC + reuse | Check CRC, then reuse the first damaged slot | A torn slot may not be safely programmable again |
| C — CRC + skip | Check CRC and skip a damaged slot | Avoids reusing a partially programmed slot |

The walkthrough reports a campaign of **1,155 power-cut scenarios** (385 per strategy), with the careful skip-on-damage design surviving all 385 modeled cases. The results are project-reported model results; reproduce them using the campaign executable and inspect its output before generalizing them to other storage designs or physical devices.

<div align="center">

<img src="docs/figures/campaign_map.png" alt="FlashForge power-cut campaign outcome map" width="88%">
<br>
<sub>Campaign outcomes presented in the project walkthrough.</sub>

</div>

## 🧠 Why QNX 8.0?

FlashForge uses QNX as more than a label in a README. Its implementation includes a QNX resource-manager entry point, QNX resource-manager and device-control interfaces, and a QNX-targeted compiler build.

The QNX-specific integration is concentrated in:

| Evidence | Repository location | Why it matters |
|---|---|---|
| Resource-manager entry point | [`src/flashforged.c`](src/flashforged.c) | QNX message-handling integration |
| Device-control contract | [`include/ff_ioctl.h`](include/ff_ioctl.h) | Geometry, erase, stats, fault, timing, and lock controls |
| QNX target build | [`build.sh`](build.sh) | Uses `qcc -Vgcc_ntox86_64` |
| Chip/core model | [`src/ff_chip.h`](src/ff_chip.h), [`src/ff_core.h`](src/ff_core.h) | Separates concurrency/timing from portable flash/fault semantics |
| Experiment programs | [`tests/`](tests/) | Exercise the device interface and modeled behaviors |

QNX resource managers and message passing provide a meaningful operating-system boundary for this lab: experiments interact with the device through a system-facing interface rather than calling every model function directly.

**Important distinction:** the repository currently builds a QNX resource-manager-style component with `qcc`; it does not claim to implement a production SPI/NOR controller or to use the QNX Driver Development Kit (DDK). The virtual storage array is in memory. Validate the exact build and runtime behavior on QNX SDP 8.0 and the target/QEMU environment you report in your submission.

## 🏗️ Architecture

```text
┌───────────────────────────────────────────────┐
│ Test and experiment programs                  │
│ ff_test · ff_campaign · ff_rt_demo · ...       │
└──────────────────────┬────────────────────────┘
                       │ POSIX I/O / devctl
                       ▼
┌───────────────────────────────────────────────┐
│ QNX resource manager                           │
│ src/flashforged.c                              │
│ /dev/spinor0                                   │
└──────────────────────┬────────────────────────┘
                       │ device operations
                       ▼
┌───────────────────────────────────────────────┐
│ Chip abstraction · src/ff_chip.h              │
│ synchronization · timing · erase suspension   │
└──────────────────────┬────────────────────────┘
                       │
                       ▼
┌───────────────────────────────────────────────┐
│ Portable NOR core · src/ff_core.h             │
│ memory array · fault engine · wear · counters │
└───────────────────────────────────────────────┘
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the component boundaries and limitations.

## 🚀 Build and run

### Prerequisites

- QNX Software Development Platform **8.0**
- QNX SDP environment configured for your installation
- `qcc` and the `gcc_ntox86_64` compiler variant used by the checked-in script
- A QNX 8.0 runtime on the target or QEMU for the resource manager and QNX-specific experiments

QNX Everywhere provides access to QNX SDP for eligible non-commercial development: [QNX Everywhere](https://qnx.software/en/developers/get-started/qnx-everywhere).

### Build

From the repository root, in a QNX-targeted shell after sourcing the environment setup script for your installation:

```sh
sh build.sh
```

The script invokes `qcc -Vgcc_ntox86_64` and defines these outputs:

```text
build/flashforged
build/ff_test
build/ff_fault_test
build/ff_campaign
build/ff_rt_demo
build/ff_inversion_demo
build/ff_gc_campaign
build/ff_wear_campaign
```

### Run and validate

The build script compiles the binaries; it does not install or launch the resource manager. Run the resource manager and experiments only in a disposable development environment, following the startup and device-path setup appropriate to your QNX image.

Before publishing a reproducibility claim, record:

1. QNX SDP version and target (hardware or QEMU).
2. Exact `qcc` target/toolchain.
3. Build output and commit SHA.
4. Resource-manager startup command and device path.
5. Test executable, command line, fault parameters, and seed.
6. Exit status and complete logs.

The detailed checklist is in [docs/BUILD_AND_TEST.md](docs/BUILD_AND_TEST.md).

> **Safety:** Do not connect this experimental resource manager to production storage or rely on it to protect user data. Model tests do not certify a filesystem, bootloader, controller, power-fail circuit, or physical flash component.

## 🧪 Visual evidence and learning material

<div align="center">

<a href="https://u19725505-star.github.io/qnx-flashforge/figures/tutorial.html">
  <img src="docs/figures/realtime_latency.png" alt="Read latency comparison during erase" width="48%">
</a>
<a href="https://u19725505-star.github.io/qnx-flashforge/figures/tutorial.html">
  <img src="docs/figures/torn_write_anatomy.png" alt="Anatomy of a torn write" width="48%">
</a>

<a href="https://u19725505-star.github.io/qnx-flashforge/figures/tutorial.html">
  <img src="docs/figures/tests.png" alt="FlashForge test evidence" width="48%">
</a>
<a href="https://u19725505-star.github.io/qnx-flashforge/figures/tutorial.html">
  <img src="docs/figures/campaign_totals.png" alt="FlashForge campaign totals" width="48%">
</a>

</div>

- [Open the animated, narrated walkthrough](https://u19725505-star.github.io/qnx-flashforge/)
- [Read the rendered technical tutorial](https://u19725505-star.github.io/qnx-flashforge/figures/tutorial.html)
- [Open the Jupyter notebook source](FlashForge_QNX_Tutorial.ipynb)
- [Browse the experiment figures](docs/figures/)

## 🏆 QNX Global Hackathon — judge alignment

FlashForge is presented as a QNX 8.0 embedded-systems engineering lab. The following maps the project to the published evaluation dimensions; it is an explanation of design intent, not a prediction of judging results.

| Published judging dimension | What the judges can inspect |
|---|---|
| **Technological Implementation** | QNX resource-manager integration, `devctl` interface, `qcc` build script, portable NOR core, seeded fault engine, experiment programs |
| **Design** | Animated/narrated walkthrough, chapter navigation, visual evidence, notebook, build guide, and architecture documentation |
| **Potential Impact** | Repeatable testing of interrupted writes and recovery logic relevant to embedded systems that persist critical state |
| **Innovation & AI Creativity** | A controllable failure laboratory that turns difficult power-loss edge cases into replayable experiments and comparative recovery tests |

**Category fit to consider:** Developer Tooling & Host Tools is a defensible fit if the submission is framed as a QNX-targeted testing and learning tool. The Low-level Software category specifically describes driver/BSP components built with the QNX DDK; this repository does not currently document DDK use, so do not claim that qualification without adding and validating it.

The official rules require a public repository, an open-source license, clear QNX 8.0 evidence, build/run instructions naming the version, target and toolchain, and a public YouTube demo under three minutes. Judges may evaluate the text, images, and video without running the project. See the [official rules and judging criteria](https://qnx.devpost.com/rules).

### Submission-readiness checklist

- [x] Public source repository and MIT license file are present.
- [x] QNX-specific source, interfaces, and `qcc` build script are identified.
- [x] Build and test guide identifies QNX SDP 8.0 and the compiler target.
- [x] Interactive walkthrough and tutorial are linked.
- [ ] Confirm GitHub Pages is successfully deployed.
- [ ] Rebuild and run on the exact QNX 8.0 target/QEMU named in the submission; retain logs.
- [ ] Record and publish a YouTube demonstration under three minutes showing the project running on its target.
- [ ] Add the final public video URL to the Devpost submission.
- [ ] Confirm the repository's GitHub About section displays the MIT license and project description.

## Repository map

```text
.
├── FlashForge_QNX_Tutorial.ipynb
├── build.sh
├── include/
│   └── ff_ioctl.h
├── src/
│   ├── flashforged.c
│   ├── ff_chip.h
│   └── ff_core.h
├── tests/
│   ├── ff_test.c
│   ├── ff_fault_test.c
│   ├── ff_campaign.c
│   ├── ff_rt_demo.c
│   ├── ff_inversion_demo.c
│   ├── ff_gc_campaign.c
│   └── ff_wear_campaign.c
└── docs/
    ├── index.html
    ├── walkthrough.html
    ├── flashforge-header.svg
    ├── ARCHITECTURE.md
    ├── BUILD_AND_TEST.md
    └── figures/
        ├── tutorial.html
        └── experiment figures
```

## License

FlashForge is released under the [MIT License](LICENSE).

---

<div align="center">

**FLASHFORGE · QNX 8.0 · REPRODUCIBLE FAILURE ENGINEERING**

[Launch the walkthrough](https://u19725505-star.github.io/qnx-flashforge/) · [Read the tutorial](https://u19725505-star.github.io/qnx-flashforge/figures/tutorial.html) · [QNX Global Hackathon](https://qnx.devpost.com/)

</div>
