# FlashForge architecture

This document describes the repository's intended software boundaries. It is a reading guide, not a certification of a successful build or target execution.

## High-level data path

```text
Test / demo programs
        |
        | POSIX file operations and devctl requests
        v
QNX resource manager (src/flashforged.c)
        |
        | resource-manager handlers
        v
Chip abstraction (src/ff_chip.h)
        |
        | synchronization and timing model
        v
Portable NOR core (src/ff_core.h)
        |
        v
In-memory flash array + fault state
```

## Components

### Resource manager — `src/flashforged.c`

The QNX-specific layer registers the device resource and handles read, write, and device-control messages. It translates operating-system requests into calls to the chip abstraction and exposes geometry, statistics, erase, reset, and fault-control operations defined by the ioctl interface.

### Chip abstraction — `src/ff_chip.h`

The chip layer owns the shared core state and synchronization. It models operation timing and demonstrates blocking erase versus an erase-suspend style mode. These timing values are simulation parameters, not guaranteed characteristics of a physical NOR part.

### Portable core — `src/ff_core.h`

The core stores the simulated flash contents and models NOR program/erase semantics, counters, wear limits, stuck bits, bit flips, and seeded interruption effects. It is intentionally separated from QNX resource-manager APIs so the model can be reasoned about and, where the test harness permits, exercised independently.

### Interfaces — `include/`

The public headers define the device-control interface and shared data structures. Treat the header definitions as the source of truth for command IDs, geometry, and structure layouts.

### Experiments — `tests/`

The test programs cover ordinary operations, fault behavior, repeated power-cut campaigns, real-time read latency, priority-inversion demonstrations, garbage-collection ordering, and wear behavior. Read the source and command-line usage before interpreting a reported total.

## Important design boundaries

- The device is an in-memory model; it does not drive a physical SPI/NOR controller.
- Simulated operation delays are not hardware characterization.
- A passing model test does not prove correctness of an application filesystem, bootloader, controller, or power-fail circuit.
- Concurrency results depend on the runtime scheduler, priorities, thread configuration, and test setup.
- Fault campaigns validate the modeled scenarios and assumptions only.

## Suggested review order

1. `include/ff_ioctl.h` — shared command/data contract.
2. `src/ff_core.h` — NOR and fault semantics.
3. `src/ff_chip.h` — locking and timing.
4. `src/flashforged.c` — QNX message integration.
5. `tests/` — experiment design and assertions.
6. `FlashForge_QNX_Tutorial.ipynb` and the rendered tutorial — narrative and analysis.
