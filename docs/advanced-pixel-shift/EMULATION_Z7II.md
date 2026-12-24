# Emulating the Nikon Z 7II with qemu-expeed: scope and plan

Target: the **Nikon Z 7II with firmware C 1.70** (`Z7_2_0170.bin`, master `eg1840_mas_01700`,
slave `eg1840_sla_01700`), the firmware every address in z7ii-extensions is for. Upstream
[qemu-expeed](https://github.com/abaeyens/qemu-expeed) emulates only the Z 6II with its
firmware 1.70; the Z 6II material below is the starting point, not a target.

References: qemu-expeed commit `663416a2eebf9ea67c6e4fd3bfe5e05606525975` (2026-12-05) and
this repository at `3fa532f` (v0.33.0). `Firmware.cs` refers to the commit the qemu-expeed
Dockerfile pins (`de8019ee…`); it is a 9.7 KB C# source file, not firmware.

## Status

| Item | State |
|---|---|
| ps_core on an emulated Cortex-A (no firmware) | **Working.** `tools/z7ii_pixelshift/emu/run.sh`: the cortex-a9 and cortex-a7 module-flag builds of the core give output bit-identical to the desktop build on a small synthetic burst, under `-M virt -cpu cortex-a7` and `-M vexpress-a9 -cpu cortex-a9`. It reports instruction counts (`-icount shift=0`), not camera timing. See the "Emulated Cortex-A run" section of `tools/z7ii_pixelshift/README.md`. |
| qemu-expeed unpacker for the Z 7II package | **Done** (section [Unpacker patch](#unpacker-patch)): on the owner's `Z7_2_0170.bin` it gives `eg1840_mas_01700` and `eg1840_sla_01700` with the `STOCK_SHA` and `STOCK_SLAVE_SHA` hashes. Commit `4f93dd2` on the qemu-expeed fork, branch `z7ii`; not sent upstream. |
| A `z7ii` machine in qemu-expeed | **Writes NEF files.** Boots to live view of the scene; a half-press and a shutter press write `DCIM/100NZ7_2/DSC_0001.JPG` (8256 x 5504, Model `NIKON Z 7_2`, 1/125 s, ISO 2000) by default, `DSC_0001.NEF` with `QUALITY=raw` (8288 x 5520, 14-bit lossless, opens in LibRaw), or both with `QUALITY=raw+jpeg` (section [Current state of the `z7ii` machine](#current-state-of-the-z7ii-machine)). Machine and capture on the qemu-expeed branch `z7ii` (`9b7ee86`); the image quality option is not committed yet. |
| Running `Z72APP.BIN` or the pixel_merge plugin in an emulator | **Loads and runs; the in-camera merge does not write yet.** With the r5 host rebuilt byte for byte from the owner's stock members, the module loads from the emulated CFexpress card, the camera reaches live view and the module's menus open (Pixel shift shooting, In-camera merge with the tagged series, the six output formats). The loader's statuses for no card, no file and damaged or wrong-version files match the host's checks. The merge itself ends with `MERGE_OUTPUT_ERROR` in the emulator before any write. Section [Module boot test](#module-boot-test). |

qemu-expeed now builds and runs natively on macOS (Apple Silicon); no Linux VM was needed.
No Nikon firmware, nor anything taken from it beyond addresses, is in this repository.

## Current state of the `z7ii` machine

Last updated 2026-12-12. The qemu-expeed documentation page `docs/z7ii.md` (branch `z7ii`)
has the commands; `docs/z7ii_addresses.md` has every Z 7II address with how it was found.

- **Machine.** `-M z7ii` next to `-M z6ii`, from one table of bodies in `qemu/z6ii.c`. The
  master's DRAM is 0x50000000..0xffffffff plus 64 KiB at 0x40000000 (Z 6II: from
  0x80100000); the RTOS memory the DMA models avoid is 0xb1800000..0xb5f00000; the
  DualEngine ring block without a slave is at 0xb7cf0000 (Z 6II: 0xc7ef0000); the MIPU
  stream page is 0x40000000 (Z 6II: 0x80000000); the sensor parameter block is at 0xb18a769c;
  the slave's LLI window shows the master's 0xb0000000 and the master's LLI DMA windows 0 and 1
  are 128 MiB each. The Z 6II machine is unchanged: booted with `Z6_2_0170.bin` it reaches
  live view, with a panel and run log identical to a build before these changes.
- **Scripts.** `param_flash.py` recognises the Z 7II master by its holder table;
  `settings_region.py` has the Z 7II settings store; `run_emulator.sh` and
  `default_settings.sh` take `MODEL=z7ii`; `drive_poweron.py` takes `EXPEED_MACHINE=z7ii`,
  assembles with LLVM when the GNU assembler is missing and runs its timeline without
  `gdb-multiarch` through a small GDB remote-protocol client (`scripts/emu/rsp_gdb.py`).
  `apply_and_build.sh` no longer needs GNU `sed`.
- **Milestones reached** (virtual time, `-icount`): boot from reset to the T-Kernel idle loop;
  the LLI window to the slave at 0x40000000, as on the Z 6II; the slave cluster up; 275 tasks
  in the task table at 9 s; the power-on event at 10 s (device-state object 0xb1818bd0);
  display and GUI up at 11 s with the shooting screen; the mode dial from the Ex MCU status
  shown on screen; the settings store restored and dumped (0x84000 bytes at 0xb2551000);
  live view of the scene at 22 s, in its colours; the second card slot ready at 10.22 s; a
  JPEG on the card after a shutter press; a NEF with the image quality set to RAW.
- **The error dialog, solved.** "Error. Turn camera off and then on again." came from the
  sensor driver's version check of the sensor parameter blob (Z 7II code 0x10305dac, blob
  +0xbe014; the Z 6II reads +0xce014): with the Z 6II blob the Z 7II read version 0. The
  synthetic blob now has a Z 7II declaration with the version byte and the black level table
  (+0xaf440) at the Z 7II offsets. Two machine fixes followed: the MIPU stream page and the
  DRAM floor of the MIPU and IIP models are per body (the Z 7II streams through 0x40000000,
  which the models took for a DRAM buffer: green frame), and the black levels (magenta cast).
  The leads looked at before (SIO channel 9, six unanswered Ex MCU requests) behave the same
  on the Z 6II.
- **Capture, solved (2026-12-12).** Three per-body fixes and the sensor port:
  1. The slave's LLI window at 0x40000000 shows the master's 0xb0000000 on the Z 7II (0xc0000000
     on the Z 6II), as both slave images' window tables say. With the Z 6II value the slave never
     got the card task's request for the second slot (an inter-engine message, module 8), so the
     slot stayed busy, the remaining-shot count 0 and the release refused. Now the count is 67,
     the release flag 0xb1869878 is 1 and conditions 0x2e and 0x61 are clear, as on the Z 6II.
  2. The InfoData keys `run_emulator.sh` sets for the Z 6II are used for the Z 7II too (same
     descriptors in both images): without them a release ends in "Error. Press
     shutter-release button to reset." on both bodies.
  3. The master's LLI DMA windows 0 and 1 are 128 MiB each on the Z 7II (64 MiB on the Z 6II),
     from the master images' window tables. The still's right part (5472 of 8288 columns) goes
     to the slave through window 2; with the Z 6II layout it went through window 3 into memory
     the slave was using (its stack pointer was in that range) and the slave stopped.
  4. Sensor: the Z 7II blob tables are declared in `synth_param_banks.py` (`SENSOR_BLOB_Z7II`:
     timing at +0xbe0c0, gain codes +0xbe480 for ISO 64..12800 (mode 3's entry +0xbe4ac),
     trims +0xbe650, gain mode bytes left zero, mode command sets +0xbf3b0 with lengths
     +0xc13b0, readout records +0xfa0 with the 8344 x 5672 still frame), and the sensor model
     has a register map per body (`SensorRegMap`): Z 7II shutter 0x0007/8, gain codes
     0x001d/0x001f/0x0893/0x0895, ISO 64 unity gain, register 0x0001 of the synthetic mode
     command sets as the still marker. The Z 6II's IMX410 path is unchanged.
  Result: the still sequence starts at 25.015 s (Z 6II 25.013 s), live view comes back and the
  card gets a 15 MB JPEG of the whole scene. The Z 6II machine gives the same flash image, panel
  and JPEG as before.
- **NEF, solved (2026-12-12).** The image quality is InfoData key 0x0501 (3 JPEG, the default;
  1 NEF; 0 NEF + JPEG) and the JPEG compression key 0x0502 (0 Fine, 1 Normal, 2 Basic), the same
  keys on both bodies. The firmware copies them at 10.06 s into the shooting state keys 0x161a
  and 0x1619, which the release and the PTP image quality property read; the earlier tries
  (0x0c02, 0x4805) were other keys. `run_emulator.sh` sets 0x0501 with `QUALITY=raw` or
  `QUALITY=raw+jpeg`; unset, nothing changes. With `QUALITY=raw` the card gets a 54.9 MB
  `DSC_0001.NEF`: `exiftool` shows Model `NIKON Z 7_2`, Quality RAW, lossless compression,
  8288 x 5520 at 14 bits, NikonNEFInfo (0xc7d5) in the raw IFD as in a real Z 7II NEF; LibRaw
  reads raw 8288 x 5520, black 1008, white 16383. The raw data is the sensor model's scene, the
  sample NEF scaled by the exposure (x 1.258 for 1/125 s ISO 2000 against the sample's 1/8 s
  ISO 100), every pixel, with no seam between the master's and the slave's columns. The Z 6II
  machine gives the same flash image, panel and JPEG as before with `QUALITY` unset.
- **Z 6II NEF only.** On the Z 6II machine `QUALITY=raw` left live view black and wrote nothing:
  the Ex MCU model did not answer request 0x0109, a master task waited for the next pushed
  block, its work queue filled, and the item that starts live view was dropped (with NEF + JPEG it
  came 0.7 ms later and got in). The model now answers 0x0109 at once; the Z 6II writes a
  28.4 MB NEF with `QUALITY=raw`, and the other outputs of both bodies are unchanged.
- **JPEG size, explained (2026-12-12).** JPEG Normal and Fine are size priority: the slave
  encodes with a quantisation scale, checks the length against a band around a target (a
  quarter of a byte a pixel for Normal, half for Fine, so 11.36 MB for 8256 x 5504 Normal; band
  about 0.8 to 1.3 times it) and encodes again with another scale when it falls outside. The
  destination is 1.3 times the target, rounded up to 512 bytes (14,768,640 bytes), so the codec
  model's cut of a too large first pass is that loop's normal path: the second pass fits. The
  codec model read the firmware's quantisation tables in the wrong order (zigzag; the registers
  hold them row by row, as a real Z 7II JPEG's tables show); with that fixed, every JPEG of both
  bodies changes size (Z 6II baseline 7,882,121 bytes instead of 8,220,246; Z 7II 14,549,305),
  the Z 6II's flash image and panel stay the same, and the Z 7II's first Normal pass is still
  18.6 MB: encoded with the same tables, the emulated picture takes twice the bytes of the
  camera's own preview of the same scene (16.0 MB against 8.2 MB).
- **Open.** What Ex MCU command 9 does is not known (the answer is the block the firmware's
  wait accepts).
  What the real JPEG codec does past its destination (stop, error or count on) is not known.
  The sensor's gain mode registers are sent
  as zero: the firmware switches them at ISO 400 (the Z 6II at ISO 800) and by gain code, but
  their values come from the camera's own sensor blob, not the firmware. Live view's readout
  records now hold 2781 x 2 and 2781 x 918 (the firmware's live view front end table gives
  2760 x 918; the width follows the Z 6II's still width / 3); the release's records 10 and 11
  are still empty, and the readout size they should hold is not known.
  qemu-expeed's `programs/` headers now give the Z 7II values when built with
  `-DZ6II_BODY_Z7II` (task table, file I/O, codec and audio calls, status words, and the 114
  task values, mapped by task id from both bodies' task tables at run time; the Z 6II build is
  unchanged), but no program has run on the Z 7II: no free memory for one is known, and the
  DOOM demo's addresses are not ported.
- **Payload area.** The Z 6II payload address 0xd0000000 is DRAM in use on the Z 7II, and so
  are the gaps of its scatter-load table; the power-on payload goes to VA 0x1001fc00, the end
  of the boot block, which the firmware's MMU maps executable and which holds only the boot
  stub in the emulated flash.

## 1. qemu-expeed: facts relevant to a Z 7II port

- **Not a QEMU fork.** It is a set of files copied into a pristine QEMU **9.1.0** tree plus
  patches (`Dockerfile:4`, `qemu/apply_and_build.sh:2-4`), configured with
  `--target-list=arm-softmmu`. Supported host: Linux with Docker and about 6 GB free
  (`README.md:70-71`).
- **`qemu/apply_and_build.sh` does the integration:** copies the board and SoC sources
  (`EG_FILES`, `:19-54`) and `mma845x.c/.h`; applies 13 core patches guarded by grep (GIC
  `gic-ident-props`, `gic-eoi-idle`, `gic-cpu-index-base`; NVMe `nvme-power-state`, `nvme-msi`;
  `icount-deterministic`, `icount-exception-cost`; ARM TCG `hflags-cpsr-changed`, `idle-wfi`,
  `cpsr-write-chain`, `spin-yield`; `gdb-break-flush`, `tb-jmp-cache-bits`), not tied to a
  camera model; adds `arm_ss.add(when: 'CONFIG_Z6II', …)` after `CONFIG_SABRELITE` and a
  Kconfig `Z6II` (default y; selects UNIMP, SDHCI, I2C, MMA845X, PCI_EXPRESS, NVME_PCI).
- **Licence:** GPL-2.0-or-later (README "Licence", SPDX headers). Large changes should first be
  discussed in an issue or by email to the author (README "Contributing").
- **Machine (`qemu/z6ii.c`).** One machine type, `"z6ii"` (`:288-299`), `cortex-a7` CPUs,
  `max/min/default_cpus = 2*NUM_CPU` (`:280-284`), `ignore_memory_transaction_failures`.
  `NUM_CPU 2`, `PERIPHBASE 0x04300000`, `NUM_IRQ 256`, `CNTFRQ 48 MHz` (`expeed6.h:36-44`).
  There is no model-selection mechanism: a new camera model means a new machine type.
  - `z6ii_init` (`:195-273`): machine properties `exmcu-push`, `exmcu-schedule`, `cd-present`,
    `sd-card-present`, `cd-insert`; master address space and 2 CPUs (`expeed6.c:425-446`);
    64 MB NOR window at `IMAGE_BASE` 0x10000000 (`z6ii.h:16-17`, CFI NOR model, 0x20000
    sectors); DRAM at 0x80100000, size 0x7FF00000; an alias of the image at 0x0 for the reset
    vector (marked TODO upstream); the flash file from env `Z6II_FLASH`; SRAM at 0x04000000
    and 0x04290000; GIC-400 (256 IRQs, at 0x04301000/0x04302000); `expeed6_install_soc`;
    DualEngine ring RAM at `RING_MAS` 0xc7ef0000; the slave cluster only when env
    `Z6II_SLAVE` is set (`:108-162`); LLI links between clusters.
- **SoC peripherals (`qemu/expeed6.c:448-524`).** Unmodelled ranges are "all-ones" windows
  that return all-ones, then 0 after 64 reads (0x04040000, 0x20000000, 0x25000000,
  0x2C000000). Modelled blocks: free-running counter 0x04266000; CRG + event FIFO
  0x04281000/0x04287000 (SPI 218); sysctl 0x04280000; GPIO 0x04282000; ExtInt 0x0426F000;
  XDMAC 0x04251000; UART_0 0x2c090000; TIMER_0..11 0x2c010000 (GIC 172-183); I2C 0x2c018000
  (accelerometer on ch 2); SIO 0x2c0a0000 (Ex MCU ch 0/1, sensor ch 8, codec ch 6); SD_0
  0x2a100000 (GIC 230, env `Z6II_SD`); PCIe RC + XQD/CFexpress as NVMe (env `Z6II_XQD`); card
  detect 0x2b000000; HDMI 0x2016c000; display 0x20140000; LLI 0x20130000; SIF 0x20060000; IIP
  0x20100000; MIPU 0x20380000; GEVG 0x20180000; MVD/SFLT/DAFI/RAW 0x20201000-0x20204000; H.264
  0x24070000; JPEG 0x24072000; IPU 0x24020000; core-B IPCU 0x24061000; audio 0x2c080000.
- **Board stubs:** `z6ii_exmcu.c` (the Ex MCU, an STM32F412 for buttons, dials and battery;
  256-byte block protocol documented in `scripts/emu/exmcu_replies.py:6-35`), `z6ii_sensor.c`
  + `sensor_model.c/.h` ("probably (a variant of) the Sony IMX410"; black 1008, white 16383 at
  `sensor_model.h:20-21`), `z6ii_nor.c` + `nor_model.c`, `mma845x.c`.
- **The SoC calls the board directly:** `expeed6_mipu.c:610` calls `z6ii_sensor_config`,
  `expeed6_sio.c:287` uses `s_sensor`/`SENSOR_SIO_CH`, `expeed6_sif.c:789-790` uses
  `s_sensor`; "Z6II"/"z6ii" appears on 18 lines across the `expeed6_*.c` files.
- **Boot path (Z 6II 1.70):**
  1. The user supplies `Z6_2_0170.bin` from Nikon's download site; the repository does not
     ship it.
  2. `scripts/unpack_fw_update.py` requires SHA-256 `5a9640b4…9d06d`, XOR-decodes from offset
     0x20 with three 256-byte tables (`Xor_Ord1/2/3`) parsed from `Firmware.cs`, reads the
     component table (big-endian count at 0x20, 32-byte entries from 0x30: 16-byte name, start,
     length) and extracts `eg1850_mas_01700` and `eg1850_sla_01700`.
  3. `scripts/make_flash_image.py` writes a 64 MB sparse file: a 2-word boot stub
     `ldr pc,[pc,#-4]` → 0x10020000 at 0x10000000, the image at 0x10020000, synthetic
     parameter banks and an optional user-settings journal. Bank layout comes from fixed
     firmware addresses in `scripts/param_flash.py:31-37` (`CRT_FILE 0x2381C14`, `CRT_VA
     0xC1800000`, `HOLDERS_VA 0xC185E5FC`, `DESCS_VA 0xC185EBA8`, count 0x51, `FIRMWARE_HI
     0x12960000`).
  4. `scripts/emu/default_settings.sh` dumps the settings store at 0xc253d000, length 0x6c000;
     `scripts/settings_region.py:29-33` hard-codes its VAs.
  5. `scripts/emu/run_emulator.sh` writes the Ex MCU replies and env vars and calls
     `drive_poweron.py`, which starts `qemu-system-arm -M z6ii -S -icount shift=N -gdb … -qmp …`
     and, through gdb, simulates the power switch. It hard-codes `IDLE 0x10107074`,
     `IDLE_REENTER 0x10107060`, `DEVICE_STATE_MACHINE 0x10204BDA`, `DEVICE_STATE_OBJ
     0xC1818BE0`.
- **Code injection without patching firmware.** `drive_poweron.py` offers `--load-before
  ADDR:FILE`, `--late-call T:FN[,r0..r3]` (runs FN from the T-Kernel idle loop; payloads at
  `CODE = 0xD0000000`) and `--snap T:ADDR:SIZE:PATH`. The DOOM demo uses exactly this.
- **Timing.** `-icount shift=N,sleep=off` (default N=3): virtual time is deterministic
  instruction counting, not cycles.
- **Not emulated** (README): AF, lens, VR and EVF, so pixel-shift capture is out of reach in
  emulation.

## 2. Z 6II vs Z 7II

### Firmware packages

| | Z 6II (qemu-expeed) | Z 7II (z7ii-extensions) |
|---|---|---|
| Update file | `Z6_2_0170.bin` | `Z7_2_0170.bin` (`README.md`, `tools/build-master/src/language.rs:55-56`) |
| Package SHA-256 | `5a9640b4…9d06d` | `fc0e94f5…19b6a`, `STOCK_PACKAGE_SHA` (`tools/build.py:18`) |
| Master member | `eg1850_mas_01700` | `eg1840_mas_01700` (`tools/build.py:160,250`) |
| Slave member | `eg1850_sla_01700` | `eg1840_sla_01700` (`tools/build.py:178,242,250`) |
| Master SHA-256 | not given | `478caf02…dbbe`, `STOCK_SHA` (`build.py:17`) |
| Slave SHA-256 | not given | `e0d2589c…8a64e1bb`, `STOCK_SLAVE_SHA` (`build.py:19`) |
| Image load base | `0x10020000` | `0x10020000`, `BASE` (`build.py:14`) |

On the Z 7II the master image is about 38 MB (`APPEND = 0x12497B78` and
`BASE + len(stock) - 2 == APPEND`), less than the 64 MB `IMAGE_SIZE` of qemu-expeed. The
Z 7II NOR size is not known.

### Unpacking: shared

The `ENCODING_TABLES` in `tools/build.py` differ in every byte from `Firmware.cs`
`Xor_Ord1/2/3`, but each table differs by a single constant (Ord1 0x40, Ord2 0xcb, Ord3 0x8b),
and those three constants XOR to 0x00, so the combined mask `o1[i]^o2[i>>8]^o3[i>>16]` is the
same byte for byte. The index also lines up (z7ii-extensions uses position+32 on
`package[64:]`, which is qemu's `i` from offset 0x20), and the container layout is the same
(32 spaces, count at 32, entries at 48 with `>16s4I`, CRC-16 per member and on the trailer).
So the qemu-expeed unpacker decodes the Z 7II package once the SHA-256, `COMPONENTS` and the
messages change. z7ii-extensions already decodes the same package for its builds.

### Model-specific parts of qemu-expeed

1. **Firmware addresses.** `qemu/z6ii_fw.h` says they are all "for the Nikon Z 6II v1.70";
   none carry over: `FW_SENSOR_PARAMS_VA 0xc18a7694` (read at +0x94/+0xb0/+0xcc/+0xd0),
   `RTOS_MEM_LO/HI 0xc1800000/0xc6100000` (DMA guard), the settings store, the
   `param_flash.py` and `drive_poweron.py` constants, and the DOOM/bare-metal stubs in
   `programs/z6ii/`.
2. **RAM layout probably differs.** The Z 6II data segment is copied to `CRT_VA 0xC1800000`.
   z7ii-extensions writes Z 7II master data at 0xB18xxxxx (app state `0xb1811e40`, the copy
   descriptor ending at `0xB18AEDB8`, the pair `(0xB18AEDC0, …)`, `build.py:97-105`), so the
   Z 7II data segment probably starts near 0xB1800000. This is an inference. If it holds,
   `RTOS_MEM_LO/HI`, `RING_MAS`, the settings store and the free payload area `CODE` must be
   re-derived.
3. **Sensor readout geometry.** `scripts/synth_param_banks.py:111-133` holds the Z 6II tables
   (14 modes with width 6104, full frame 6104x4040, 4K DX 3976x2250), the gain law and the
   per-mode command sets. `iip_model.h:57-58` assumes a 6048-wide band and `scripts/fe_raw.py:21`
   a 6064x4040 NEF. The Z 7II raw is **8288x5520** (`ps_core.h`, `lens_correction.h:68`) with
   the image area **8256x5504** at 16,8 (`custom_wide_af/geometry.c:119`). The Z 7II readout
   widths, line counts, gain codes and sensor command sets are not known.
4. **Black level.** `SENSOR_BLACK14 1008` matches the black level of Z 7II NEFs (1008 on all
   four sites in the two CC0 samples), so it probably carries over.
5. **Parameter flash banks** (overheat limits, AE tuning, sensor blob; `synth_param_banks.py:7-24`):
   Z 6II offsets; the Z 7II layout is unknown.
6. **Naming.** Machine `z6ii`, env `Z6II_FLASH`/`Z6II_SLAVE`/`Z6II_SD`/`Z6II_XQD`, SD label
   `"NIKON Z6II"`, `out/eg1850_*`.
7. **Ex MCU replies** (`qemu/z6ii_exmcu.c`, `scripts/emu/exmcu_replies.py`): whether they
   contain model-identifying bytes is unknown. A model or body check at boot, from the Ex MCU,
   the NOR or the parameter banks, is the main boot-blocking unknown.
8. **CPU count.** The machine reserves 2×NUM_CPU CPUs; the slave cluster is built only with
   `Z6II_SLAVE` (`z6ii.c:108-120`).

**Probably shared** (same EXPEED 6 SoC, not checked on Z 7II hardware): the `expeed6_*.c`
peripheral models, the dual Cortex-A7 clusters (`NUM_CPU 2`, `PERIPHBASE 0x04300000`,
`NUM_IRQ 256`), the LLI window map, RAM at 0x80100000 and SRAM at 0x04000000. The Z 7II peer
window `Z72_PEER_BASE 0x40000000` (`host/dual_host.h:12-13`) and master RAM addresses such as
`0xb18aedb8` and `0xc1017d60` sit inside qemu's RAM region. No source gives the real memory
size of either camera.

### What z7ii-extensions already knows (Z 7II C 1.70)

All of these are in upstream code; none were added on this branch.

- Host patch points: hook `0x1044E010` and append address `0x12497B78` (`build.py:14-16`,
  `host/host.ld:3`); the copy descriptor at file offset `0xC018`, ending at `0xB18AEDB8`; the
  value pair at file offset `0x140C4`, `(0xB18AEDC0, 0x12AF750)`; entry trampolines in
  `host/entry.S:9-15`.
- Master firmware calls: alloc/free `0x1034fe31`/`0x1034fe7f`, delay `0x103dc539`, tick
  `0x1062e59d`, cache invalidate `0x1034fa29` (`host/platform.h:8-12`); native release
  `0x103ba6eb`; geometry words at `0x103a573c` and `0x10354834` (`geometry.c:118`).
- Slave firmware calls (`host/slave_startup.c`, `host/slave_entry.S`): alloc `0x10069db9`,
  free `0x10069e07`, `tk_ext_tsk` `0x1003c5b4`, and `0x10036009`, `0x1003bc3c`, `0x1003c2f0`;
  slave entry `0x100b5d27`.
- `0x01700072` (`extensions/tools/module.py:12`, `sdk/abi/z72.h:6`) is the project's own module
  target tag, not a Nikon model ID. There is no Nikon model-ID check in the repository.
- `tools/slave_loader_qemu.py:76` runs the slave loader on a QEMU machine
  `nikon-z72-slave-lab`, which is defined neither in qemu-expeed nor in this repository.

## 3. Plan for a `z7ii` machine

**Inputs required:**
- The camera owner's own `Z7_2_0170.bin` (Z 7II C 1.70), downloaded from Nikon's
  [Z 7II firmware page](https://downloadcenter.nikonimglib.com/en/download/fw/561.html) (also
  listed on the [Z 7II product page](https://downloadcenter.nikonimglib.com/en/products/558/Z_7II.html)).
  Its SHA-256 must equal `STOCK_PACKAGE_SHA` (`fc0e94f5…`). It must never be committed or
  shared, and neither may the extracted `eg1840_*` files or values copied from them beyond
  addresses.
- A Linux host or VM with Docker and about 6 GB free.
- A few of the owner's own Z 7II NEFs, for the scene and the parameter tables.
- Ghidra, for the reverse-engineering steps.

**Steps:**

1. **Fork and branch (about 1 hour).** Before any large work, open an issue or email the
   qemu-expeed author, as its README "Contributing" section asks.
2. **Unpacker (about 1 hour).** Add `--model z7ii` with the SHA, component names and messages.
   The tables need no change. Decisive test: the outputs match `STOCK_SHA` and
   `STOCK_SLAVE_SHA`. Prepared: see [Unpacker patch](#unpacker-patch).
3. **Refactor the board out of the SoC (2-4 days).** A board-ops struct (sensor config, sensor
   SIO channel, `FW_*` values, RTOS range, env-var prefix) in place of the direct `z6ii_*`
   calls in `expeed6_mipu.c:610`, `expeed6_sio.c:287` and `expeed6_sif.c:789`; a second
   TypeInfo `"z7ii"`, `CONFIG_Z7II` and the meson/Kconfig lines in `apply_and_build.sh`; keep
   the `Z6II_*` env names as fallbacks. Check that z6ii still boots (needs the Z 6II firmware
   and Docker).
4. **First Z 7II boot with peripherals unchanged (1-3 days).** Build the flash with
   `make_flash_image.py` (same image base), run with the UART console, trace with gdb until it
   stalls or faults. Unknown ranges read as all-ones, so failures show up as hangs.
5. **Re-derive firmware addresses in Ghidra (1-3 weeks; the bulk of the work):** the data
   segment (`CRT_FILE/CRT_VA`; the copy descriptor at file offset 0xC018 is a lead), the
   parameter-bank holders and descriptors, the T-Kernel idle PC and loop signature, the
   device-state machine and object, the settings store and the `settings_region.py` VAs,
   `FW_SENSOR_PARAMS_VA` and its offsets, the RTOS memory range and a free area for `CODE`.
   Bindiffing eg1850 against eg1840 is the fastest route but also needs the Z 6II firmware.
6. **Parameter banks and sensor (1-3 weeks; highest risk):** synthesise Z 7II banks; find the
   readout modes for 8288x5520, the gain law and the command sets; port `sensor_model.h`, the
   IIP band width and `fe_raw.py`. A wrong sensor ID or readout may block boot or capture.
7. **Ex MCU and keys (days):** port the reply files and the status-block offsets.
8. **Cards and the module path (1-2 days):** build SD and XQD images, check which card the
   firmware mounts as `A:` and which as `B:`, then boot a host-patched package
   (`tools/build-master.py`) with `Z72APP.BIN`. Breakpoint `extension_result`, or read the
   loader state at `0xb18aedb8`.

**Effort.** Roughly 4-8 weeks of part-time reverse engineering to reach a boot to the live
view; steps 2-3 are a few days.

**Risks:** a model or body check at boot; Z 7II-specific peripherals or address differences
beyond the RAM-layout hint; the 45.7 MP sensor protocol and readout tables; the host
requirements; the legal line (addresses and original code only, never firmware bytes).

**Files a `z7ii` machine would touch in qemu-expeed:** `qemu/z6ii.c` (copy or parameterise
`z6ii_init`, `z6ii_build_slave`, `z6ii_machine_class_init`, the TypeInfo), `qemu/z6ii.h`,
`qemu/z6ii_fw.h`, `qemu/z6ii_sensor.c`, `qemu/sensor_model.c/.h`, `qemu/iip_model.h/.c`,
`qemu/fe_model.c`, `qemu/expeed6_sif.c`, `qemu/expeed6_mipu.c`, `qemu/z6ii_exmcu.c` and the
Ex MCU scripts, `qemu/z6ii_nor.c`/`nor_model.c`, `qemu/expeed6.c` (`expeed6_install_soc`,
`RTOS_MEM_LO/HI`, `z6ii_cpu_reset`), `qemu/expeed6.h` (if base addresses or IRQs differ),
`qemu/expeed6_sio.c`, the card-slot env names in `expeed6_gpio.c`, `expeed6_cd.c`,
`expeed6_sd.c`, `expeed6_pcie.c`, `qemu/apply_and_build.sh`, and the scripts
`unpack_fw_update.py`, `param_flash.py`, `settings_region.py`, `make_flash_image.py`,
`synth_param_banks.py`, `emu/default_settings.sh`, `emu/run_emulator.sh`,
`emu/drive_poweron.py`, `fe_raw.py`.

## 4. Unpacker patch

A local qemu-expeed branch `z7ii` on top of `663416a` with one commit (`4f93dd2`,
"unpack_fw_update: --model z6ii|z7ii"). It is not upstream.

- `scripts/unpack_fw_update.py` gains `--model z6ii|z7ii` (default `z6ii`). The `z7ii` entry
  uses `STOCK_PACKAGE_SHA` `fc0e94f5…19b6a` and the members `eg1840_mas_01700` /
  `eg1840_sla_01700`, the values in `tools/build.py`. The decode function and the XOR tables
  are unchanged. The old `FIRMWARE_SHA256` and `COMPONENTS` names still hold the Z 6II values,
  and the Z 6II error message is unchanged.
- Two hidden flags for tests only: `--firmware-cs PATH` (the default
  `/opt/nikon-firmware-tools/Firmware.cs` exists only inside the Docker image) and
  `--test-skip-sha256`. Without the second flag, a file whose SHA-256 differs is refused as
  before.

**Test:** `tools/z7ii_pixelshift/emu/qemu_expeed_unpack_test.py` (needs numpy and the pinned
`Firmware.cs`). It checks:

- The XOR tables, in code: Ord1/Ord2/Ord3 differ from `build.py`'s `ENCODING_TABLES` by the
  single constants 0x40, 0xcb and 0x8b, and the combined mask is equal at all 2^24 positions
  (the full period of the mask).
- Synthetic packages, one per model, with the `build.py` container layout (header, directory,
  CRC'd members, trailer), encoded with `build.transform_payload`, holding random bytes in five
  members (two decoys, the master, an older `_01600` master and the slave), about 0.58 MB in
  all. `build.container_members` accepts them.
- With `--test-skip-sha256`, the patched unpacker recovers the master and the slave byte for
  byte in both modes. Without the flag the synthetic files are refused. The wrong model fails
  with "no component".
- z6ii is unchanged: the default with no `--model` gives the same files, and the upstream
  `decode`/`write_components` (read from `origin/main` with `git show`) give the same decoded
  package and members.

Result: all checks pass, in about 1 s.

```sh
curl -fsSL -o WORK/Firmware.cs "https://raw.githubusercontent.com/simeonpilgrim/nikon-firmware-tools/de8019ee30db7fe7bc61e520da289078ae82dcaa/firmware%20decode/firmware%20decode/Firmware.cs"
python3 tools/z7ii_pixelshift/emu/qemu_expeed_unpack_test.py \
    --qemu-expeed PATH/TO/qemu-expeed --firmware-cs WORK/Firmware.cs --work WORK/unpack
```

**With the owner's `Z7_2_0170.bin`** (their own download, never committed or shared):

```sh
cd PATH/TO/qemu-expeed
python3 scripts/unpack_fw_update.py --model z7ii --firmware-cs WORK/Firmware.cs -o out Z7_2_0170.bin
shasum -a 256 out/eg1840_mas_01700 out/eg1840_sla_01700
```

The two hashes must be `STOCK_SHA` (`478caf02…dbbe`) and `STOCK_SLAVE_SHA`
(`e0d2589c…8a64e1bb`) from `tools/build.py`. That is the decisive check that the real file
decodes; the synthetic test covers only the format and the code. Inside the Docker image,
`--firmware-cs` can be left out. Delete `out/` afterwards.

## 5. Running the merge

How z7ii-extensions loads a module on the camera (upstream code): the loader is built into
the firmware at `0x12497b78` (`host/host.ld:3`); `host/entry.S` hooks the firmware's startup
and calls `extension_boot` (`host/host.c`), whose worker waits for the camera app
(`0xb1811e40`) and a card, then `load()` opens `B:\Z72APP.BIN` (SD) or `A:\Z72APP.BIN`
(CFexpress), checks the 64-byte `Z72M` header and CRC, applies `R_ARM_ABS32` relocations and
calls `z72_main(&api)`. Modules are built by `extensions/tools/module.py` with
`clang --target=arm-none-eabi -mcpu=cortex-a9 -mthumb -mfloat-abi=soft -Os -fPIC -ffreestanding`
(slave modules `cortex-a7`). `pixel_merge/output.c` and `job.c` call Z 7II firmware file and
timer functions directly. So a module cannot run on qemu-expeed's Z 6II machine.

Three ways to run the merge, in order of effort:

- **A. ps_core bare-metal on `qemu-system-arm` (implemented).**
  `extensions/plugins/pixel_merge/core/` is freestanding (no libc, no floats, no malloc, no
  mutable statics) and needs only callbacks: `ps_source.read_rows`, `ps_hal` (`ticks_us`,
  `cancelled`, `progress`, `yield`) and `ps_sink.emit_rows`. `tools/z7ii_pixelshift/emu/`
  builds it with the module flags plus a `_start` and a linker script, feeds a synthetic Bayer
  burst, folds the output into hashes and prints them with `ps_profile` over semihosting,
  modelled on upstream `tools/slave_loader_qemu.py`. Runs on macOS with Homebrew QEMU; no
  firmware.
- **B. Inject ps_core into qemu-expeed's Z 6II machine** with `--load-before`/`--late-call`,
  as its DOOM demo does, using the Z 6II stubs in `programs/z6ii/z6ii.h`. This would measure
  the merge under the real RTOS with other tasks, caches and the scheduler, and read input from
  the emulated XQD. It still does not load `Z72APP.BIN`, the loader or the Z 7II SDK. Not done.
- **C. Full fidelity: the `z7ii` machine** (section 3), booting a host-patched
  `Z7_2_0170.bin` built with `tools/build-master.py --stock-package …`, `Z72APP.BIN` and a
  NEF series on the emulated card, a gdb breakpoint on `extension_result` (`host.c:119-122`)
  and `--snap` of the progress. Whether `A:` maps to the card qemu-expeed exposes as XQD is not
  known.

### Timing caveats

- `-icount` measures retired instructions mapped to virtual time. It does not model the
  Cortex-A7 pipeline, caches, DRAM bandwidth, card speed or competing tasks. Emulated seconds
  are not camera seconds, and wall-clock time under QEMU means nothing either.
- Use the emulator for **relative** comparisons: mode A against B, instructions per output
  pixel, arena peak, the per-stage split from `ps_profile`.
- The only camera timings are the project's legacy-merge figures: 4-shot merge 74.411 s (TIF)
  and 75.011 s (NEFX) (`docs/pixel-shift.md:86`); 16 shots about 4 min (JPEG) and about 8 min
  (DNG) (`docs/pixel-shift.md:88`). They used the legacy `output.c` path, not ps_core.
- Modules build with `-mcpu=cortex-a9` while qemu-expeed models the cores as Cortex-A7; the
  emulator run covers both flag sets. Hardware divide on the camera is not verified
  (ARCHITECTURE.md).

### Module boot test

`tools/z7ii_pixelshift/emu/boot/boot_test.sh` (opt-in; see the tool README) runs these
boots; the numbers below are from one full run (machine on the qemu-expeed branch `z7ii`,
`VTIME=1`, with the slave).

- **Host.** `tools/build.py --master` does not give the r5 master: the host code it compiles
  is 3,288 bytes with clang 23 and 3,468 bytes with Apple clang 17, against 3,236 bytes in r5,
  and `build_package` then refuses it. `emu/boot/r5_members.py` applies the code and patch
  list embedded in `tools/build-master/src/patch.rs` to the stock members instead and gets
  the r5 `MASTER_SHA` and `SLAVE_SHA` exactly.
- **Power-on time.** The host's worker polls 100 times at 100 ms from its own start; the
  camera application is ready (`0xb1811e40`) about 9.8 to 9.9 s after that start whatever the
  power-on time, and the card about 0.2 s after the power-on. With qemu-expeed's default
  power-on at 10 s the loader ends `NO_CARD` (poll 100); powered on between 2 and 9.5 s it
  loads at poll 98 or 99 (10.37 to 10.48 s after the host start).
- **Boots with the module** (CFexpress, power-on 2, 2.5, ... 9.5 s and four repeats at 4 s,
  20 boots): all `LOADED` from slot 0 (729,228-byte file), `z72_main` returned 0, live view
  the same as without the module (mean absolute difference 0.00), Photo Shooting Menu >
  Pixel shift shooting the same panel in every boot, no other emulator messages.
- **Other cards:** no card → `NO_CARD`; card without `Z72APP.BIN` → `NO_FILE`; module plus
  slave module → `LOADED`, slave loader `Z72_SLAVE_LOADED` with an image address; a bit flip
  in the slave module → master `LOADED`, slave loader `Z72_SLAVE_BAD_CRC`; a truncated slave
  module → master `LOADED`, the slave loader state left untouched (no transfer).
- **Damaged files** (`boot_check.py variants`): truncated to half, truncated by 4 bytes,
  garbage, wrong ABI, wrong target, BSS too large, entry outside the image → `BAD_HEADER`;
  header only, zero length, over 4 MiB → `BAD_SIZE`; bit flip in the image or in the
  relocation table → `BAD_CRC`; bad relocation with a valid CRC → `BAD_RELOC`; a module whose
  `z72_main` returns 1 → `MODULE_FAILED`. In every case the camera reached live view with no
  module menus and nothing else changed.
- **Other module versions:** the v0.33.0 and v0.32 modules (`main`, `4885bd2`) load
  (`LOADED`); their menus differ, so the key script lands on another page.
- **SD card:** the 1.70 firmware does not read qemu-expeed's SD slot yet ("Cannot access
  this memory card"), so the host's SD-first order and SD errors could not be tested.
- **In-camera merge** (synthetic 4-frame chart, series tags from `nx_expand_note`, 1 GB
  CFexpress card): the gallery lists the series and the format page shows all six rows.
  - DNG advanced fast and adaptive: "Not enough memory" with the pool 0 ladder (pool figures
    in `CAMERA_INTEGRATION.md`, "What the camera has").
  - With the pool 1 fallback, and for TIF and legacy DNG: "Merge failed" at 5 %, result
    `MERGE_OUTPUT_ERROR` (0x10f, read from the module's memory), with `used` 0, so
    `merge_output_paths` failed: no `Synthesis` folder was created, and with the folder made
    beforehand no file was created in it. Where the firmware's directory or file calls
    fail in the emulator is not known yet.
  - After every attempt the four NEFs on the card were byte-identical to the originals and no
    `.TMP` file was left.
  - The camera glue's pixels were checked on the host instead: `camera_glue_harness` on the
    same four NEFs gives the desktop tool's DNG pixels (adaptive, FNV-1a
    `b3f8ca4db5537c0d` on both).

## 6. Firmware and legal notes

- Get firmware only from Nikon's official download site: `Z6_2_0170.bin` for the Z 6II path,
  as qemu-expeed's README requires, and the owner's own `Z7_2_0170.bin` for Z 7II work. Never
  commit or share it or anything taken from it beyond addresses; qemu-expeed excludes it for
  the same reason (`README.md:28-30`).
- NEF test inputs should be the owner's own Z 7II photos or openly licensed samples (the two
  CC0 raw.pixls.us files).

## Paths

- This repository: `tools/build.py` (constants at lines 14-19, `ENCODING_TABLES`,
  `transform_payload` at 114-127), `host/host.c`, `host/host.ld`, `host/platform.h`,
  `host/entry.S`, `extensions/tools/module.py`, `extensions/sdk/module.ld`,
  `extensions/build_modules.py`, `extensions/plugins/pixel_merge/core/ps_core.h`,
  `extensions/plugins/pixel_merge/output.c`, `extensions/plugins/pixel_merge/job.c`,
  `tools/slave_loader_qemu.py` and `tools/slave_loader_qemu.c` (template for the semihosting
  harness), `tools/z7ii_pixelshift/emu/`, `docs/pixel-shift.md`.
- qemu-expeed: `scripts/unpack_fw_update.py`, `scripts/emu/drive_poweron.py`,
  `scripts/emu/doom.sh`, `scripts/emu/run_emulator.sh`, `scripts/emu/make_sd_image.py`,
  `qemu/z6ii.c`, `qemu/z6ii.h`, `qemu/z6ii_fw.h`, `qemu/expeed6_sd.c`, `qemu/expeed6_pcie.c`,
  `programs/z6ii/z6ii.h`.
