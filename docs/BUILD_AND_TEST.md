# Build and test guide

## Prerequisites

- QNX SDP 8.0 installed.
- QNX environment configured by sourcing the `qnxsdp-env.sh` script for your installation.
- `qcc` available for the `gcc_ntox86_64` target used by `build.sh`.
- A QNX 8.0 runtime for the resource manager and QNX-specific demonstrations.

## Build

From the repository root, run:

```sh
sh build.sh
```

The script creates `build/` and invokes `qcc` for the resource manager and test/demo programs. If your installed target variant differs, adapt the compiler option deliberately and record the change.

## Outputs specified by build.sh

- `build/flashforged`
- `build/ff_test`
- `build/ff_fault_test`
- `build/ff_campaign`
- `build/ff_rt_demo`
- `build/ff_inversion_demo`
- `build/ff_gc_campaign`
- `build/ff_wear_campaign`

These are output names in the script; their presence is not confirmed until the script has run successfully.

## Validation checklist

- [ ] Record QNX SDP version and compiler target.
- [ ] Run `sh build.sh` and retain complete compiler output.
- [ ] Run `ff_test` and `ff_fault_test` in the supported environment.
- [ ] Run campaign executables; record seeds, counts, and exit codes.
- [ ] Run real-time and priority-inversion demos with documented priorities and runtime configuration.
- [ ] Run garbage-collection and wear campaigns.
- [ ] Verify the resource-manager device path and devctl interface on target.
- [ ] Repeat important fault cases with the same seed to check reproducibility.

## Safety and interpretation

Use a disposable development VM or test target. Do not connect this experimental resource manager to production storage or rely on it to protect user data. Power-cut behavior, timing, wear, and recovery outcomes are controlled by software assumptions; they do not establish a particular hardware part's electrical behavior or endurance.

## Troubleshooting

- `qcc: command not found`: source the QNX SDP environment script and confirm the installation path.
- Missing QNX headers: verify the QNX SDP development components and target are installed.
- Wrong compiler variant: compare installed target names with `-Vgcc_ntox86_64` in `build.sh`.
- Runtime-only failures: capture target version, resource-manager startup command, device path, test command, and complete logs.
- GitHub Pages 404: confirm Settings → Pages uses branch `main` and folder `/docs`, then inspect the latest Pages deployment in Actions.
