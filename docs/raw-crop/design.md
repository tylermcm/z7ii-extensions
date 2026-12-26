# Permanent RAW crop for the digital teleconverter: design

Target: Nikon Z 7II, stock C 1.70, host 1.70-r5. Base tree: `probe44` (test build 8, efa9001).
Goal: with the teleconverter at 1.4x or 2.0x a NEF holds only the picture the photographer framed. The pixels outside are gone from the file, in every program, with nothing to undo.

Order of importance: no photo lost or damaged, no hang, then crop, then speed.

Words used here: **strip** = the compressed RAW data, last piece of the NEF. **Hand-over** = the moment the camera is about to write a finished NEF and our hook runs. **Main / companion** = the two processors. **Commit** = the point after which bytes of the photo are changed.

---

## 1. Decisions

| Question | Decision | Why |
| --- | --- | --- |
| When | In memory, at the hand-over, before the camera writes the file | The camera then writes and registers one normal file. Replacing a saved file needs two renames, breaks burst delete and FTP, and leaves a moment without a .NEF name. |
| Where | Each processor crops its own photos, on an own low-priority task. The hook starts it and waits | Main cannot read companion strips: all of them lay above 0xd0000000, outside its window (11 of 11 logged). Copying 60 MB across would cost more than the work. |
| How | Two steps. Step 1 reads the whole strip and changes nothing. Step 2 only moves bits | Everything that can fail, fails in step 1. |
| Unexpected | The photo is saved whole with the existing crop tag, as today | This path already exists and stays untouched. |
| Lengths | First versions keep every length and address the camera knows. Only the TIFF byte count changes. The rest of the old strip becomes zero | No native structure has to be understood or changed. Files stay about 65 MB until a later build shortens them (section 9, build 12). |
| Full JPEG in the NEF | Cropped by the same job, without new compression (from build 11). Until then it stays whole | Its 16x8 blocks fit both crop windows exactly. No encoder hook needed. |
| Small previews | Already cropped by `preview_crop.c`, not touched here | RAW-only works by the log. RAW+JPEG is fixed in `w10/previews.patch`, not yet tested on a camera. |
| Default | Off ("keep full RAW") | It is the only setting that destroys picture data. |

Limits of the first releases: FX, size L, 14-bit, lossless, 8288x5520 only. Everything else keeps the crop tag: 12-bit, lossy, uncompressed, DX, 16:9, M, S, pixel shift, pre-capture. 1:1, 5:4 and the Viewfinder area shapes are never cropped in RAW.

---

## 2. What is proven and what is not

**Proven by the camera log (test build 8, 20 NEFs, 11 companion, 9 main)**
- Four pieces in file order: header, 1620x1080 JPEG, full JPEG, strip. The strip is last and has no padding. Sizes add up to the file total.
- Header 20 of 20: 8288x5520, 14 bit, format 3, curve `46 30`, start values 2048, CropArea 16,8,8256,5504.
- Header and strip pages are uncached (0x14422) in the table of the owning processor. Strips start on a 512-byte boundary.
- Files are written one after the other, 262 to 526 ms each. 526 ms is the longest time this path is known to be busy.
- All lens blocks pass their CRC-16.

**Proven by tests on a computer** (four public Z 7II files; ARM code in an emulator)
- `w10/budget-tmp/walk.h` in two steps gives exactly the bytes of the independent reference `raw/nefcrop.c` for l14, l12, c14, in place. The read ends exactly at the strip length.
- Same-length file as section 5 describes (cropped strip, zero tail, edited header, blanked tag), l14, l12, c14 at both factors: raw pixels identical to the original window in LibRaw, 6 of 6. darktable developed l14 at both factors and RawTherapee l14 at 2.0x. dcraw reads the new sizes. exiftool reports the same two remarks as for the original. Scripts: `w10/design-tmp/layout.py` builds the files, `pix.py` compares them.
- Full JPEG cropped in place without new compression: the picture is identical to `jpegtran`, 6 of 6. The output always stayed at least 143 KB behind the input. Prototype: `w10/design-tmp/jcrop.c`, `jcmp.py`.
- What step 1 catches (l14, `w10/design-tmp/refuse.c`): a strip that was already cropped, 2 of 2 refused. End not written yet (64 KB to 2 MB), 6 of 6 refused. A foreign block of 512 B to 16 KB, 12 of 12 refused. **One flipped bit: only 12 of 60 refused.** Step 1 proves that the data has the right structure, not that every bit is right. Hence the checksums in section 4.

**Assumed, not proven**
- How long the hand-over may be held. Nothing above 526 ms is known.
- Speeds: companion about 1.5 to 2 s, main about 3.7 to 4.8 s per photo with one core, without the JPEG. Calculated from model cycles.
- The strip buffer is not used by anyone else while the hook holds it. That the space behind the strip, up to its capacity, is free.
- With Backup, both cards get the same strip buffer.
- The lens scaling rule, known from other Nikon bodies. The term at 0x40 of block 5 does not follow the known formula on this camera (stored 0.0606, calculated 0.0446).
- That camera playback and NX Studio, Adobe, Capture One, DxO, Apple accept the result. None was tested.

---

## 3. Where the code runs

### Companion photos
`before_card_peer` (event 0x42070001, slot 0xb29005f0) runs in a task on main while the companion waits for the acknowledgement that the native handler sends later. Nothing is written before our hook returns.

1. Main checks the packet as `probe_raw_peer()` does and unpacks it with 0x104ee77b into **own static buffers**, then resolves the pieces with 0x104ef019 and 0x104eefc5.
2. Main writes a request into the shared mailbox. A new companion task does all reading, checking and later writing. It reads the photo with its own processor, never through the 0x40000000 window.
3. Main polls the reply every 5 ms (sleep 0x103dc539), as `subject_af_peer.c` does.
4. When the hook returns, the native handler unpacks the packet again, so anything changed must be changed in companion memory.

The task: `Z72_AF_SLAVE_TASK`-style descriptor, created next to `z72_pixel_merge_peer_start()`, priority 85 like the pixel merge task (after JPEG and AF at 80), 12 KiB stack. It polls the mailbox every 25 ms like `warm_worker`. That costs up to 25 ms per photo and needs no change to `receive_wake`. Do not run it on the AF task: that one also serves `z72_jpeg_reserve()`.

### Main photos
Notice 0x041b0030 `before`, already used by `z72_xpan_photo_events`. It comes before the card task starts. The hook starts a main task (`z72_native_task_start`, stack 8192, priority 30 as in `subject_af.c`, below the GUI's 26) and waits for it the same way. Using a task instead of the notice context keeps the stack need known and lets the hook leave at a deadline.

The card-task slot 0xb23af25c would be the more natural place, but `pre_capture` owns it and refuses to run if another value is there. Move there only if build 9 shows that holding the notice blocks the display.

### Rules for both
- State is separate per processor. Addresses of the two processors overlap in number: always choose by route, never by address.
- One job at a time per processor. A second one gets `BUSY` and falls back to the tag.
- Order in `photo_xpan`: `before_card_peer` first tries the crop. Only if the photo was not cropped, it calls today's `z72_xpan_nef_xmp_peer()`. `photo_orientation` also edits this header in the same main task, before or after us, never at the same time. Our edits are single fields, never a copy of the whole header.
- While waiting, main calls every 500 ms: 0x106533d5(3), 0x103db2c1() (as `merge_refresh_timers()`), and `note_activity()`.

### Reading fast
Both strips are uncached. Reading them as they are costs roughly 2 s more. Use an own temporary cached view, built like `jpeg_wbwa.h` and `direct64.h`:

- 80 sections (capacity 0x04c65400 can touch 78). Companion view at 0x56000000, right after the JPEG window (0x500 + 96). Main view at 0x1e000000, right after the 64 MB LUT view. **Both places are assumed free.** Take them only if every one of the 80 entries holds the stock fault value (`section<<20` or 0). Otherwise use the slow way below.
- Entry `(pa|0x14426)`, set with compare-and-swap, table cleaned, TLB entry dropped with `c8,c3,3`, then every 4 KB page checked with `direct_translation()`. On release restore each old value with compare-and-swap. If one changed, retire the window until power-off.
- Drop the lines of the view before reading (invalidate by address, block by block ahead of the reader). The view is never dirty before the commit, so nothing can be lost.
- Never share the JPEG window, the LUT lease or the JPEG DMA channels.
- Fallback without a view: copy 64 KB blocks with plain word reads into a cached buffer, keeping at least 26 KB ahead of the reader (one row has at most 8288 x 24 bits). The kernel takes the base pointer per row, so both ways use the same code.

---

## 4. Exact order of steps

`cw,ch` = 5952,3968 (1.4x) or 4032,2688 (2.0x). `left=(8256-cw)/2`, `top=(5504-ch)/2`, `rw=cw+32`, `rh=ch+16`. That is raw 5984x3984 at (1152,768) or 4064x2704 at (2112,1408). All even, so the colour pattern stays.

**A. Gates, on main, no photo byte read**
1. RAW crop is On, and `z72_xpan_capture_area()` is a teleconverter area. Take the area once and keep it for this photo.
2. Not `z72_photo_powering_off()`, not `pixel_running()`, `z72_photo_capture_owned(0)==0`.
3. ID type 1 (NEF), valid ID, context+0x27fa==0, +0xe7==0, record+0x1c==0. Main route also request+4==0, request+0x360==0, 1 to 4 files.
4. All four pieces resolve to 0, padding at most 512, size at most capacity, sum equals record+0x18, strip padding 0.

**B. Read and check, on the owning processor, nothing changed**
5. Header: `II*\0`, find every tag by walking the directories, never by fixed offset. Exactly one RAW directory with 0x106==32803, 8288x5520, 14 bit, 0x103==34713, one strip. Strip offset equals total minus strip size, byte count equals strip size. MakerNote 0x93==3, 0x96 starts `46 30`, 0x45==16,8,8256,5504, 0x99==4144,2760, 0x1b size 8288x5520 at 0,0.
   If the header already shows the cropped size: result `AGAIN`, change nothing and add no tag (see Backup).
6. Lens block 0xc7d5: absent is fine. If present, blocks 5, 6, 7 must have the known shape and a correct CRC.
7. Strip step 1, `read_strip()`: every row, all values between 0 and 16383, **end exactly at the strip length** (last byte).
8. Strip step 2 as a **dry run**: `write_rows()` with the store left out. Gives output length and checksum. For every row the output must end at or before the byte where that row's input starts.
9. Full JPEG (from build 11): SOF 8256x5504, sampling 21/11/11, no restart markers, one scan. Read all 1,420,032 blocks, end exactly at EOI, dry run with length, checksum and lead of at least 16 bytes. A JPEG that does not fit stays whole and does not stop the RAW crop.
10. Edit list: up to 40 entries `{offset, size, old bytes, new bytes}` built in private memory, new CRCs included.
11. Reply `READY` with lengths, checksums, times.

**C. Decision, on main**
12. Look again: not powering off, deadline not passed, same record, setting still On. Then write the commit word for this sequence number. **Only main can commit. The worker never writes to a photo without it.** Main may cancel at any time before and go on at once, without an answer, because an uncommitted worker only reads.

**D. Commit, on the owning processor. From here the photo is changed**
13. Compare the old bytes of the whole edit list with the header once more. Any difference: result `CHANGED`, nothing written.
14. 2.0x only: first write the finished strip into the free space **behind** the original (15 MB needed, at least 17.9 MB there), read it back uncached, compare with the dry-run checksum. Different: result `CHANGED`, photo still whole. Equal: copy it to the start of the strip. For 1.4x (31 to 32 MB) there is no room: move in place.
15. While moving, sum the output again. It must equal the dry run. If not: finish steps 16, 18 and 19 so that most of the photo can still be decoded, leave the full JPEG whole, result `BROKEN`, and stop the feature until power-off.
16. Zero the rest of the old strip. Clean every written line, `dsb`.
17. Full JPEG: move in place, new SOF size, EOI, zero the rest.
18. Header edits, one field at a time, byte count included. `dsb`.
19. Main photos: overwrite the inserted `<rdf:Description ... crs:HasCrop ...>` line with spaces. Companion photos: the tag is simply not added.
20. Reply `DONE`. The hook returns and the camera writes the file.

The photo is changed from the first write into the original strip on (end of step 14). After that there is no decision that can fail, only bounded loops over notes that were already used once in the dry run. Header and JPEG come last on purpose: if the camera dies or the worker stops in the middle, the full JPEG of the photo is still whole for as long as possible.

**If something goes wrong after the commit.** The hook waits as long as the progress counter moves. If it stands still for 3 s, the hook returns and the file is written as it is, with result `BROKEN` in the log. That RAW is damaged, its full JPEG probably is not. This is the only path that can damage a photo, which is why builds 9 and 10 exist.

Deadlines before the commit: companion 4 s, main 10 s, until build 9 gives real numbers. Then twice the longest measured time. No progress for 2 s before the commit also cancels. The crop task has a low priority, so short pauses during a burst are normal.

---

## 5. What changes in the file

| Field | New value |
| --- | --- |
| RAW directory 0x100, 0x101 | rw, rh |
| 0x116 rows per strip | rh |
| 0x117 byte count | new strip length. 0x111 (offset) stays |
| MakerNote 0x45, bytes 4 and 6 | cw, ch. 16,8 stay |
| 0x1b, words 3 to 6 | rw, rh, left, top. Words 0 to 2 (11, 8288, 5520) stay |
| 0x99 | rw/2, rh/2 |
| Exif 0xa405 focal length in 35 mm | (old x 8256 + cw/2) / cw, for example 25 becomes 35 or 51. 0 (unknown) stays 0 |
| Lens block 5 distortion, 6 vignetting, 7 lateral colour | scaled, see below, new CRC |

For these files that is 84 bytes in 27 places. Unchanged: 0x96 (curve and start values, the start values are used again for the first rows), 0x97, all other lens blocks, capture data. AF points in 0xb7 still refer to the whole sensor, so a program that draws them may show them in the wrong place. Document it.

**Lens scaling.** `s=cw/8256` = 31/43 (1.4x) or 21/43 (2.0x). Data starts 10 bytes into 0xc7d5. Block 5 and 6: count `n` at +16, pairs `{value, denominator}` from +20. For `i<n` with denominator above 1: `value = round(value * s^(n-i))`. Block 7: the same twice, second count at +20+8(n+1). CRC-16 polynomial 0x1021, start 0xffff, over all bytes before it, stored little-endian. Use constants in 2^30, 64-bit multiply, no division. The checking script must use the same constants, or the last digit can differ:

| | s | s^2 | s^3 | s^4 | s^6 | s^8 |
| --- | --- | --- | --- | --- | --- | --- |
| 1.4x | 774092943 | 558067005 | 402327376 | 290049969 | 150750687 | 78351222 |
| 2.0x | 524385542 | 256095265 | 125069780 | 61080590 | 14568167 | 3474614 |

Term at +0x40 of block 5: as `raw/build.py` does (find x with f(x) = old value, store f(s x)). The rule is unknown. The DX photo of build 9 should show how the camera itself does it: a DX NEF is Nikon's own centre crop. Take 0x1b, 0x45, 0x99 and all lens values from that comparison, and change the table above if the camera does it differently.

**Lengths.** Record, descriptors, wire words, capacities and addresses stay as the camera set them. The file keeps its size, with zeros after the new strip. This also makes a second write of the same buffers correct.

---

## 6. How it works together with the rest

| Feature | Behaviour |
| --- | --- |
| Adobe crop tag | Exactly one of the two. Cropped file: no tag. Not cropped: tag as today. A cropped file with the tag would be cropped twice in Lightroom. |
| Playback | Full screen and thumbnails show the cropped small previews. Zoom uses the full JPEG inside the NEF: whole picture until build 11, cropped afterwards. |
| Date stamp | Only in JPEGs and previews. The RAW is not touched. The stamp in the full JPEG, if there is one, can be cut by the crop. Check in build 11. |
| 3D LUT, grain | Works on JPEG data. No shared window, lease or channel. LUT already limits the camera to single photos. Both together only add waiting time. |
| Pre-capture | `z72_photo_capture_owned` refuses. It takes whole NEFs out of the hand-over. They keep the tag behaviour of today. |
| Pixel shift | `pixel_running()` refuses. The in-camera merge only accepts 8288x5520 and would refuse cropped files. |
| RAW+JPEG | Two IDs. Only type 1 is touched. The separate JPEG is cropped at encoding as today. |
| Overflow, RAW on one card and JPEG on the other | One NEF, one hand-over, nothing special. |
| Backup | The NEF comes twice, probably from the same buffers. A second crop would destroy it. Three guards: the header already shows the crop (`AGAIN`); a list of the last 8 cropped strips per processor (address, exposure number context+0x2858, first 64 bytes, output length), where a match with a whole header gets only the header edits from the stored list; step 1 refuses a cropped strip. In build 10 any exposure number seen twice stops the feature until power-off. Backup is supported only after build 9 has shown the addresses. |
| Factor changed after the photo | `note_activity()` runs while a crop waits, so the factor cannot change under a waiting photo. The new factor is applied up to one crop time plus 2 s later than today. |
| Burst, full buffer | Files leave one after the other, so waits add up: four photos about 10 to 13 s, calculated. When the memory is full the camera stops taking photos, as it does today, only earlier. No forced single release. |
| Image review | The review of a photo may appear later by the crop time. |
| Standby | Display and standby timers are refreshed while a photo waits. |
| Power-off | Before the commit: cancel, save the whole photo with the tag. After: finish, at most about half a second by calculation. |
| Empty battery, battery removed | The photo in memory is lost, as with any photo not yet written. The time at risk grows by the crop time. Say so in the docs. |
| Lens Exif rewrite | Appends after the file is closed and only needs the directories. Works with a zero tail by reading the code. Test it. |
| RAM output (context+0x27fa is 1 or 2) | Not our route. File stays whole. |
| Multiple exposure, HDR, focus shift | Cannot be recognised. Their single NEFs would be cropped like any other. Document it. |
| In-camera RAW processing | Unknown for a cropped size. Try with test photos in build 10. |

---

## 7. Menu

Photo Shooting Menu > Digital teleconverter becomes a page with two rows, built like `photo_xpan/menu.c` (parent page, two child pages):
1. **Teleconverter**: Off, 1.4x, 2.0x (today's page).
2. **Crop RAW files**: On, Off. Default Off.

File `TELERAW.CFG` through `Z72_EXTENSION_SETTINGS("TELERAW",0x31575254u,valid)`. Not part of the U1-U3 profiles: turning the mode dial must never switch on a setting that removes picture data.

Help text: "On: the RAW file keeps only the enlarged picture. The rest is lost for good. FX, size L, 14-bit, lossless compression. Other RAW files keep every pixel and open cropped." The present help text ("NEF keeps every pixel") must change. Same text in both Chinese forms.

In build 9 the second row is called **RAW test wait** (On, Off, not saved).

---

## 8. Code

Work in a clone, on a branch from `probe44`, after `w10/previews.patch` if that is accepted.

**New, in `extensions/plugins/photo_xpan/`**

| File | Content |
| --- | --- |
| `raw_crop.h` | Result codes, request, order, reply, log record |
| `raw_crop_core.c/.h` | TIFF walk and checks, strip kernel (from `walk.h`, 14 index bits, about 19 KB of tables), JPEG kernel (from `jcrop.c`, with 10-bit tables and a slow path instead of 65,536 entries), lens scaling, CRC, edit list. **No camera address in it.** Compiled for both processors and for the computer tests |
| `raw_crop_memory.h` | Cached view, block copy, cache lines, clocks, one variant per processor (`Z72_STAMP_SLAVE`) |
| `raw_crop_slave.c` | Companion task |
| `raw_crop.c` | Gates, hooks, waiting, main task, log |

**Changed**

| File | Change |
| --- | --- |
| `photo_xpan/xpan.c`, `xpan.h` | `before_card_peer` = crop first, then tag. Log source |
| `photo_xpan/jpeg.c` | 0x041b0030 also starts the main job. `note_activity()` made visible |
| `photo_xpan/nef_xmp.c` | `blank_crop()`: finds exactly the text `add_crop()` wrote and replaces it with spaces |
| `live_lut/lut_peer.h`, `full_master.c`, `still_jpeg.c` | Mailbox fields after `previews`, version raised (53 with date stamp, 51 without, if previews.patch took 52 and 50), start of the companion task |
| `digital_teleconverter/menu.c` | Section 7 |
| `build_modules.py` | `raw_crop.c`, `raw_crop_core.c` in `z72_photo_xpan`; `raw_crop_slave.c`, `raw_crop_core.c` in `build_slave()` next to `preview_crop.c` |
| `docs/digital-teleconverter.md` | Both languages, limits, log section |

**Mailbox.** Three blocks, each on its own 64-byte lines, each with one writer. Written, cleaned, then the sequence number, cleaned again, as in `subject_af_peer.c`.
```c
struct raw_crop_request {            /* main */
    u32 mode,area,exposure;
    u32 header,header_bytes,strip,strip_bytes,strip_room,jpeg,jpeg_bytes,jpeg_room;
    u32 check;                       /* xor of all words above and the sequence number */
    u32 sequence;
};
struct raw_crop_order { u32 what,sequence; };                      /* main: COMMIT or CANCEL */
struct raw_crop_reply { u32 sequence,state,result,progress; struct raw_crop_record record; }; /* worker */
```
States: `IDLE, READING, READY, WRITING, DONE`. The main task uses the same structures in normal memory.

Results: 0 not run, 1 checked, 2 cropped, 3 again. Refused: 16 busy, 17 pieces, 18 other feature, 19 header, 20 format, 21 lens, 22 memory view, 23 value, 24 end, 25 does not fit, 26 power, 27 time, 28 changed, 29 no worker. 31 broken.

**Memory** (static): row notes 63,744 B, strip tables 19 KB, JPEG row notes and tables about 40 KB, 64 KB block, log 12 KB. About 200 KB per processor. The module limit is 12 MiB image and BSS; main has about 1.4 MiB left, the companion about 5.6 MiB.

**Compiler.** No integer division (use `target("hwdiv")` on main only for the 35 mm value). Copy structures word by word, otherwise `__aeabi_memcpy` appears. Read shared words as volatile.

**Checksum**, the same everywhere: over little-endian 32-bit words, the last one filled with zeros, `a+=w; b+=a`, both modulo 2^32, start 0.

**Speed, only after the first log.** The second core can start in the middle of the strip and finds the right place by itself (160 of 160 trials gave identical results, `split.c`). Calculated gain about 1.65.

---

## 9. Builds

### Build 9: reads and measures, changes nothing
No code that writes into a photo exists in this build. Everything after step 12 is left out by `#ifdef Z72_RAW_CROP_WRITE`, not by a setting.

For each NEF with the teleconverter on, on both processors:
- Steps 1 to 11, including the JPEG and the whole edit list.
- Sum over the whole strip before and after the work. Equal sums show that nobody changed the buffer meanwhile. The time for it is the real memory speed.
- Once per power-on: speed of 8 MB read uncached and through the cached view, and which sections of the address map are free.
- 0x60 bytes of the main strip descriptor (object at owner+0x41c), needed later to shorten files.
- With the teleconverter off: only header fields and the lens block (for the DX comparison).

**Wait Off (default): the hand-over is not delayed.** The job starts and the hook returns at once. The worker reads while and after the camera saves. If the buffer is used again meanwhile, the job must notice and report it. The photo is saved exactly as with build 8 plus the time of the gates.

**Wait On: tests how long the hand-over may be held.** The hook waits a fixed time, whether the job is finished or not: 1 s for the first photo after switching it on, then 1 s more each time, up to 8 s. Main and companion count separately. The next step is only taken after the previous NEF of that processor was closed (0x041f0002). A job that is not finished goes on after the wait, as with Wait Off. Powering off ends the wait at once. This part can make the camera report an error or lose that photo, so it is for test photos only.

What build 9 cannot tell: whether writing works. That is build 10.

**Go on to build 10 only if**
1. At least 20 photos have result 1, from both processors, and none has 23 or 24.
2. For at least one NEF of each processor the computer gets the same strip length, output length, output checksum, edit list and JPEG checksum from the file on the card.
3. Both strip sums are equal in every photo that was held longer than its job took.
4. The camera saved every photo up to a wait of twice the longest job time of that processor.
5. No error message, no hang, and controls kept working.

If the wait limit is lower than needed: use the second core first. If main still does not fit, move the main job into the card task. Do not ship a version in which only companion photos are cropped: every other photo would differ.

### Build 10: writes, 2.0x only
- Crop RAW files = On, 2.0x. 1.4x is checked but not written.
- The finished strip is first built behind the original and compared (step 14), so the photo stays whole until a checked copy exists in memory.
- Full JPEG in the NEF stays whole: a second picture of every test photo.
- Stops itself until power-off after any result 28 or 31, or when an exposure number comes twice.
- The checksum of the strip in the saved file must equal the one in the log.
- Test photos only.

### Build 11: 1.4x in place, and the full JPEG
Same checks. Lens correction is compared by numbers: the same scene once cropped and once with Crop RAW files Off, developed with the same settings. The user only has to say whether the own RAW program opens the file.

### Build 12: finish
Shorter files (companion: strip size wire +0x2c, file total +0x148, padded total in +0x154 to +0x15c; main: descriptor +0x58 and record +0x18, only after the logged descriptor has confirmed them; the resolver must give a matching sum again, otherwise keep the length). Backup. Second core if needed. Texts and docs. Test probes removed.

---

## 10. Log

New section `raw_crop`, last 48 photos, eight hexadecimal numbers per line:

| Line | Numbers | Proves |
| --- | --- | --- |
| `photo` | count, route, ID, area, mode, result, detail, wait wanted ms | what happened |
| `place` | strip address, bytes, room, header address, bytes, JPEG address, bytes, exposure | buffers, Backup, reuse |
| `time` | view, header, sum, strip read, strip dry run, JPEG read, JPEG dry run, whole job, in ms | cost of each step |
| `strip` | end byte, output bytes, smallest lead, sum a, sum b, output a, output b, second sum equal | step 1 and 2 |
| `jpeg` | size, sampling, output bytes, lead, output a, output b, bytes left over, result | JPEG crop |
| `edits` | count, sum a, sum b, lens state, old and new 35 mm, 0x1b mode, CRC bits, tag state | header |
| `hold` | hook start, hook end, closed, GUI passes meanwhile, longest GUI gap, power flags, strip used again at, task | holding is harmless |
| `write` | commit time, move ms, zero ms, written a, written b, behind-copy a, b, answer | builds 10 and later |

`speed` once per processor: uncached MB/s, view MB/s, first section of the view, longest free run, entry type, table address, core, reserved. `desc`: the main strip descriptor. The GUI count comes from `before_live_idle`.

Reader: `tests/raw_crop/read_log.py LOG [NEF ...]` prints one line per photo in words and compares with the files. It takes the photo by ID and strip length.

---

## 11. Tests to write

1. **`tests/test_raw_crop.py`** (Unicorn, both processors' compiled code, pattern of `test_preview_crop.py`, made-up strips small enough to run fast, sizes as parameters):
   - output equals the reference, both factors; output length, sums, edit list
   - **build 9 variant: all photo memory mapped read-only; any write is a test failure**
   - refused without a single write: wrong size, 12 bit, lossy, other curve, two strips, wrong order of pieces, padding on the strip, sum wrong, end one byte short or long, value out of range, unfinished end, already cropped strip, broken lens CRC, unknown lens block
   - no commit: worker never writes. Cancel in every state. Commit for an old sequence number is ignored
   - header changed between check and commit
   - photo of the other route at the same address; two jobs at once
   - Backup: second hand-over with the same header, and with a second whole header
   - power-off flag before and after commit; worker stops before and after commit; missing worker; other mailbox version
   - view: entry already used, entry changed meanwhile, page check fails
   - nothing written outside strip, JPEG and the listed header fields; nothing beyond the strip size except the copy of step 14, never beyond capacity
2. **`tests/raw_crop/reference.py`**: independent reference (not the camera code) for strip, lens, CRC, JPEG. Runs on full NEFs if a folder is given, compiled `raw_crop_core.c` against `nefcrop.c` and `jpegtran`. Samples are not added to the repository.
3. **Tag**: `add_crop` then `blank_crop` leaves valid XML, same length, no `crs:` left. In `test_digital_teleconverter.py`.
4. **Menu**: two rows, saved value, not in U profiles, help texts fit (`test_menu_help.py`, `test_menu_placement.py`).
5. **Log**: reader against a made-up log, including cut lines.
6. **Damage**: turn each check off in turn. At least one test must fail for each.
7. Existing tests run unchanged. Both modules build and stay under the size limit.

---

## 12. What the user does

### Build 9
Before: battery above half, a card without important photos, **test subjects only**. Copy both files, `Z72APP.BIN` and `Z72SLV.BIN`, as they are (they are sent one by one, not zipped). RAW: size L, 14-bit, lossless compressed, image area FX. Card slot 2: Overflow.

Part 1, nothing is delayed. Wait about 8 s between single photos.
1. 2.0x, RAW only: 6 photos.
2. 1.4x, RAW only: 6 photos, three at ISO 64 to 100 and three at ISO 12800.
3. 1.4x, RAW+JPEG: 6 photos.
4. 2.0x, RAW only: one burst of 4.
5. Teleconverter Off, same lens, zoom and focus: one photo in FX, one in DX. Then back to FX.
6. Setup Menu > Export log. This is log 1.

Part 2, the camera waits longer and longer. A photo may be lost here.
7. RAW test wait On, 2.0x, RAW only: 16 single photos. Take the next one only when the card lamp has been off for 3 s. If an error appears or nothing reacts for 30 s: note how many photos were taken, switch off, if needed take out the battery, and go on with step 10.
8. One burst of 4.
9. Export log **before switching off**, because switching off clears it. This is log 2.
10. RAW test wait On again (it is Off after every start). One photo, and switch the camera off right after the shot. Switch it on. Is the photo there in playback?
11. Only if there are two cards: slot 2 to Backup, Wait Off, four photos, Export log, back to Overflow. This is log 3.

Send the logs, and if possible three NEFs: two photos in a row from step 1 (one from each processor in most cases) and the DX photo. A NEF has about 65 MB. If that is too much for the phone, the logs alone still answer everything except point 2 of the go-ahead list.

Picture quality is not judged by eye. Whether the photos are right is decided from the logs and the files.

### Build 10
RAW crop On, 2.0x, test subjects: 6 single photos RAW only, 6 RAW+JPEG, one burst of 4, one photo with switching off right after it. Zoom in on one in playback, open one in the RAW program normally used, and say whether both work. Export the log before switching off, send log and two NEFs. Real portraits only after build 11 has passed.

---

## 13. What only the camera can settle

1. How long the hand-over may be held on each route, and whether display and controls keep working meanwhile.
2. Real times per step, for both processors, at low and high ISO.
3. Whether the cached view works at the chosen addresses, and the speed with and without it.
4. Whether the strip buffer stays untouched while held, and how soon it is used again.
5. Whether the space behind the strip is really free.
6. Backup: same buffers, same header, same order?
7. How the camera marks its own DX crop: 0x1b first word, 0x45, 0x99, lens values and the term at 0x40.
8. Contents of the main strip descriptor.
9. Whether playback, zoom, in-camera RAW processing and image review accept a cropped NEF, and a smaller full JPEG inside a full-size file.
10. Whether the camera finishes a held photo when switched off.
11. How many photos of a burst fit before the camera has to wait.
12. Size of the full JPEG in RAW-only and RAW+JPEG photos (expected 8256x5504, never logged).

Not the camera but the user's computer: whether the RAW program in use opens the samples `raw/sample/teleconverter-1.4x.NEF` and `-2.0x.NEF`, with correct lens correction. This was asked before and is not answered. **If the program refuses them, the whole plan changes. Ask first.**

---

## 14. Risks

| Risk | Guard |
| --- | --- |
| The camera gives up while we hold the file, photo lost | Build 9 holds nothing by default and finds the limit step by step on test photos. Deadline before the commit |
| Worker stops after the commit: the RAW of that photo is damaged | Bounded loops only, already run once dry. 2.0x keeps the original until a checked copy exists. Header and JPEG last |
| Cache view shows old data or loses writes | Own window, page check, invalidate first, clean every written line, read-back uncached (2.0x), checksums |
| Another part of the camera changes the strip meanwhile | Two sums in build 9. Dry-run sum against written sum later |
| Cropped twice (Backup) | Three guards in section 6. Feature stops itself in build 10 |
| Wrong processor's memory | Route decides, never the address. Test with equal addresses |
| Only every second photo cropped | Both processors or no release |
| Cropped and tagged | Tag blanked in the same commit, test on the XML |
| Raw program rejects or miscorrects the file | Samples first, DX comparison, full JPEG stays whole until build 11 |
| Photographer regrets the crop | Default Off, plain warning, not in U modes |
| Slow bursts | Said in the docs with measured times. Second core |

---

## Review findings

**Do not build from this design before these are fixed.** Two independent reviews; nothing was run on a camera.

### Review 1: fix_first

- **high**, raw-crop-design.md section 9, build 9 "Wait Off (default)"; same rule in section 4 step 12 ("Main may cancel ... and go on at once, without an answer") and in Wait On ("A job that is not finished goes on after the wait"): The default mode of the first camera build keeps working on the strip after the camera has taken the memory back. It is not harmless: the job throws away cache lines of memory that already belongs to another photo or to the LUT table. "The view is never dirty before the commit, so nothing can be lost" is wrong, because an invalidate acts on the physical memory, whoever wrote the line.
  - Evidence: PROVEN BY THE LOG (027.log): the same strip address held another finished photo 456 ms after the previous close (files 17 and 19, main), 584 ms (8 and 10, main), 787 ms (4 and 6, companion), 862 ms (0 and 2, companion). The design calculates 3.7-4.8 s for main and 1.5-2 s for the companion, so the job outlives its buffer in every quick series.
    PROVEN BY CODE: the shared invalidate helper is mcr c7,c6,1 without a clean (sdk/abi/slave_peer.h:63). direct64.h fills the 64 MB LUT table through a cached window and only does a dsb, no clean, so its newest lines exist only in the cache. The repository's rule is the opposite of the design: direct64.h "Never retain a camera image pool address after giving its lease back", pre_capture_ring.h "No borrowed image pointer survives its native output callback / slave acknowledgement".
    ASSUMED: that strip and LUT table use the same pool. Strip addresses taken in the same quality setting lie exactly 26 and 38 units of 0x34c800 apart, which is the unit of pool 15, where the LUT lease is taken. The damage itself (wrong colours in a later JPEG) was not reproduced, no cache model is available.
  - Fix: Read only while the camera still owns the photo. Set a stop flag in the 0x041f0002 notice of that ID (it comes before the ACK and before the main lease is released). The worker checks it every row, releases its view and answers, and the notice waits for that answer with a short limit. In the default mode log how many rows were done in how many ms and calculate the full time from that. Use the same stop-and-answer step for every cancel, deadline and power-off. Replace c7,c6,1 by clean+invalidate c7,c14,1 in this job, or use only the uncached 64 KB block copy in build 9.
- **high**, raw-crop-design.md section 3 "Reading fast" (view at 0x56000000 on the companion) and section 6 "3D LUT, grain: No shared window"; extensions/plugins/live_lut/jpeg_wbwa.h:95-102: With 3D LUT, grain or both on, the JPEG encoder on the companion will use the RAW job's window as its own. When the RAW job releases it, the encoder loses its mapping in the middle of a picture. That is a data abort: the companion hangs and photos not yet written are lost. This is possible in build 9, also while the photo is properly held.
  - Evidence: wbwa_begin() searches all 4096 table entries for any cached window (0x14426, memory above 0xc8000000) over its picture and skips only the LUT range 0x1a000000. The planned view has exactly these attributes.
    TEST I RAN (unchanged wbwa_begin compiled for the computer, simulated section table, strip address from the log): with the 78-section RAW view present the encoder took it for the whole picture (rows at 0x56200000-0x58d53fc0, 0 own windows) and verify_plane accepted it. After the view was released, 5504 of 5504 rows had no mapping. A picture that only ends below the strip and shares no byte with it still sent 95 rows through the RAW view, because the strip starts at 0xdafe8000 inside a 1 MB section.
    ASSUMED: that a working picture really lies in or next to the strip memory. The log has no picture addresses. wbwa_begin runs only with LUT or grain on.
  - Fix: Skip sections 0x560-0x5af in the search loop of wbwa_begin(), as is done for D64_VA, and add a test for it. Until then build 9 must refuse the cached view when LUT, grain or glow is on, and the user steps must say to switch them off. The simplest first build uses no cached view on photo memory at all.
- **high**, raw-crop-design.md section 4, "If something goes wrong after the commit" (builds 10 and later): If the progress counter stands still for 3 s after the commit, the hook returns and the camera writes the file, but nobody stops the worker. A worker that was only delayed continues later and writes into memory that by then holds the next photo. One damaged photo can become two, and the second one is not even marked.
  - Evidence: The order block knows only COMMIT and CANCEL, and CANCEL is defined only before the commit. The worker runs at priority 85 behind JPEG and AF at 80 (companion) and at 30 behind the GUI (main), so a delay does not mean it is dead. By the log the strip memory can hold the next finished photo 456 ms after the close. The design calls this "the only path that can damage a photo", but it covers only the photo being written.
  - Fix: Add ABANDON to the order block. The worker reads it before every row and before each later step, and never writes again once it is set. The hook sets it and waits for the answer before it returns. Raise the worker's priority for the time after the commit. If no answer comes at all, end the feature until power-off and block new commits. Test: worker stopped after the commit, hook returns, worker resumed, not one byte may change.
- **medium**, raw-crop-design.md section 1 "Unexpected: the photo is saved whole", section 6 Backup, section 9 build 10, section 12 build 10: The fallback fails for a second copy of the same photo. After the first copy was cropped there is no whole photo left in memory. If the second copy has its own, untouched header, step 1 refuses the strip and the file is saved with a whole header and a cropped strip. The RAW on card 2 is then unreadable. Build 10 only "stops the feature", and its steps do not tell the user to stay on Overflow.
  - Evidence: TEST I RAN: original header of sample l14 with the 2.0x strip and zeros behind it: LibRaw reports "data corrupted" and refuses the file. Whether Backup reuses the strip and builds a second header is unknown, the log has no Backup photo. The "list of the last 8 strips" would repair this, but section 9 does not say it is in build 10.
  - Fix: Before any commit read the card plan (owner+0x10 on main, both slots set to RAW in the settings for companion photos) and never crop when the same NEF goes to two cards. Build 10 must contain the stored header edits for a second copy, not only the stop. Add "slot 2: Overflow" to the build 10 steps.
- **medium**, raw-crop-design.md section 3 "Order in photo_xpan" with Wait On in section 9; build_modules.py FEATURES order; photo_orientation/peer_write.c: In Wait On the hold comes before our own writes to the companion's header. If the companion gives up during the hold, main still writes the crop tag and the orientation into a header buffer that may be used again. The test would then not only lose the photo it is testing, but could change another one.
  - Evidence: Section 3: before_card_peer first runs the crop job (with the hold), then z72_xpan_nef_xmp_peer(), which writes with 0x105bf507. photo_orientation is registered after photo_xpan and writes after it as well. Neither reads the ID or address again after a pause. Today these writes come milliseconds after the event. That the companion gives up at all is unknown, it is what Wait On is meant to find out.
  - Fix: Write tag and orientation first, hold last. After the hold read ID, wire+0x120 and the strip address again through 0x105bf529 and compare. If they differ, log it. For later builds do the same check directly before the commit and before every header write.
- **medium**, raw-crop-design.md section 12, build 9 part 2, steps 7 and 8: The instructions can make the user pull the battery from a camera that works normally. After 16 photos both counters can be at 8 s. The burst of 4 then takes about 32 s plus writing, while the rule says to switch off and if needed remove the battery when nothing reacts for 30 s. That loses the waiting photos and can damage the card. The rule "card lamp off for 3 s" may not help either.
  - Evidence: PROVEN BY THE LOG: files leave strictly one after the other across both processors, the next one starts 4-5 ms after the previous close (files 1-2, 5-6, 6-7). So the waits add up: 4 x 8 s = 32 s. The write itself takes only 262-526 ms and comes after the hold. ASSUMED: the lamp may be dark during the hold, because the card is not used yet. The design does not mention this.
  - Fix: Leave out the burst in Wait On, or reset the wait to 1 s for it. Do not refer to the lamp: tell the user to wait 20 s between photos by the clock. Set the limit to 60 s, and take out the battery only if switching off does nothing for another 60 s.
- **medium**, raw-crop-design.md section 9, conditions 1 and 4 for build 10; section 4 deadlines: The test cannot give the answer that the go-ahead needs. Condition 4 asks for a proven wait of twice the longest job, but the ladder ends at 8 s and main is calculated at 3.7-4.8 s without the JPEG, so up to 9.6 s and more would be needed. The main deadline of 10 s would also be longer than anything tested. Condition 1 (no result 23 or 24) will fail in the planned Wait Off burst, because the buffer is reused before the job ends.
  - Evidence: Numbers from the design itself, and the reuse times from the log (456-862 ms) against a main job of several seconds. The result list has no code for "buffer was reused".
  - Fix: First use a test that risks nothing: test build 8 already logs start and close of every NEF. Photos on a slow SD card should show how long the stock camera itself keeps both routes busy, since the companion waits for the ACK and the main notice task waits for the card task (assumed for slow cards, not measured). Then run the ladder to 12 s, keep the deadline at or below half of the longest proven wait, count only held photos for condition 1, and add a result code for reuse.
- **low**, raw-crop-design.md section 11, test 1 "all photo memory mapped read-only; any write is a test failure": This test does not prove that build 9 leaves photos alone. It cannot see cache invalidates or changes to the section table, and these are the two ways build 9 can do damage.
  - Evidence: TEST I RAN (Unicorn 2.1.4, as in the repository tests): mcr c7,c6,1 and c7,c14,1 on a read-only page run without any fault, only a str is reported.
  - Fix: Add a code hook that catches cache instructions, as tests/test_preview_crop.py already does from line 372. Fail on every c7,c6,1 outside the module's own buffers. Check that all table entries are restored before the hook returns or the stop is answered.
- **low**, raw-crop-design.md section 3 "Main photos": z72_native_task_start, stack 8192, priority 30: The named function cannot set priority 30. Built as written, a job that uses the processor for seconds runs at the priority of the native template task, which is not known, possibly level with or above the GUI.
  - Evidence: sdk/core/native_task.h copies the 28-byte template and changes only core, stack and one half-word. Priority 30 is set only in sdk/core/subject_af.c:129, in its own start function.
  - Fix: Use z72_subject_af_start_task() or set descriptor word 1 to 30 in the same way. Create the task once, not per photo, and sleep 1 ms every few rows.
- **low**, raw-crop-design.md section 4, steps 14 and 15 at 2.0x: If the final copy at 2.0x does not match its checksum, the design marks the photo as broken, although a checked copy of the finished strip still lies behind the original.
  - Evidence: Step 14 compares that copy before the original is touched. By the log 17.9 MB or more are left behind the strip and about 15 MB are needed, so it still exists in step 15.
  - Fix: Copy again from the checked copy (at most twice) before steps 16 to 19, and use BROKEN only if that also fails.

Checked: ANSWER FOR THE FIRST CAMERA BUILD: as written, build 9 can harm a photo, although it never writes into one. The risk in the default mode comes from working on after the camera has taken the memory back, and from a cached window that the LUT/grain encoder picks up. In both cases a later photo or the camera is affected, not the photo being checked. Without LUT, grain or glow I found no concrete way to damage a photo in Wait Off, but the job still works in foreign memory. Wait On can lose a photo, as the design says itself. After the first two findings are fixed I see no remaining path to a changed photo in the default mode.

HELD UP
- Companion: before_card_peer runs before the native handler, which writes, closes and sends the ACK (sdk/core/card_peer.c, pre_capture). Main: 0x041b0030 comes before the card task is scheduled (comment in pre_capture/capture.c, code that ran on a camera).
- No hook is taken from another feature. The card-task slot really belongs to pre_capture, and the design leaves it alone.
- Log: 20 of 20 files have four pieces, sums match, strip last without padding, header and strip uncached. All companion strips lie above 0xd0000000, so main cannot read them. The room behind the strip ends before the next piece of the same photo, smallest free space 17.9 MB.
- Processor chosen by route and not by address: correct, the address ranges do overlap. Separate state per processor is described.
- Only main commits, and commit and cancel come from the same writer, so there is no race between them.
- Unchanged file length is the safest choice for the first writing build.

TESTS I RAN (computer only, nothing on a camera)
- Reuse times of the strip buffers from 027.log.
- Unchanged wbwa_begin() against the planned view, three cases.
- Unicorn: cache instructions on read-only memory.
- LibRaw: whole header with a cropped strip.
Scripts are in w10/checksave-tmp (reuse.py, alias.c, cp15.py, second.py).

STILL ASSUMED, no log or code settles it: how long either route may be held, what the companion does when it waits too long, whether display and controls keep working during a hold on main, Backup buffers and headers, power-off during a hold, and whether 0x1e000000 and 0x56000000 are free (the design checks this at run time). With Wait On and an early end at power-off, step 10 of the user test shows only a short hold. It does not show what happens if the camera is switched off after a commit.

NOT CHECKED: the crop kernel, lens scaling, JPEG crop and RAW programs. I changed nothing in tcpr, probe44 or the design file.

### Review 2: fix_first

- **high**, raw-crop-design.md section 5, 'Term at +0x40 of block 5: as raw/build.py does'; section 2 'The rule is unknown': The prescribed rule for the distortion scale term gives a wrong value for the user's own lens. The correction would then ask for picture data outside the cropped file. This does not damage pixels, but it is written permanently into the photo.
  - Evidence: PROVEN by running it on the lens block in logs8/027.log (id 0379d1e1, 25 mm in 35 mm terms). Coefficients 65636/-11511/-106274, stored term -21419/2^20 = -0.0204. f(x)=stored has TWO roots, 0.470 and 1.283. raw/build.py picks 1.283 and stores -0.0496 at 1.4x and -0.0328 at 2.0x. The largest value of the scaled curve along the crop border is only -0.0153 and -0.0073.
    
    The rule also misses Nikon's own crop file for the Z5II pair 7738 -> 7740: -0.0207 calculated, -0.0319 stored.
    
    The meaning of the term is not unknown. The base tree documents it in docs/advanced-pixel-shift/LENS_METADATA.md and core/ps_lens.h: scale m = 1/(1+e), which keeps the corrected frame filled. That was fitted against the camera's own JPEGs of two Z 7II photos (m 0.9432/0.9428 measured, 0.9429/0.9425 calculated).
    
    With build.py's value the edge samples at 1.036 (1.4x) and 1.026 (2.0x) of the frame, so 3.6% and 2.6% outside.
    
    ASSUMED: that Adobe and NX Studio use the term the same way. ExifTool's notes say so for Adobe. The two sample NEFs use l14, a lens with only one root, so they cannot show this error.
  - Fix: Drop the root search. Use new term = max(old term, largest value of the scaled polynomial along the crop border, radius 0.5547 to 1, about 16 points in fixed point).
    
    Calculated results: l14 keeps 0.0606, so the mapping of the full photo is unchanged. The user's lens gets -0.0153 and -0.0073, and the edge samples at exactly 1.000. Leaving the term unchanged would give 1.005 and 1.013 for the user's lens, so that is not enough either.
    
    Add the user's logged lens block as a test case. If the border check fails, do not crop. Let the DX photo of build 9 confirm the rule.
- **high**, raw-crop-design.md section 9, build 9 'Steps 1 to 11, including the JPEG', wait ladder 'up to 8 s', go condition 4 'twice the longest job time': By the design's own numbers, build 9 cannot meet its own condition for going on to build 10. The main job is far longer than the quoted 3.7 to 4.8 s, and the wait test stops at 8 s.
  - Evidence: I reran the ARM kernel in the emulator at 10.77 bits per pixel, like the user's files (10.42 to 10.88). One read pass plus one move is 507 M (2.0x) and 525 M cycles (1.4x). Divided by the assumed 110-137 M cycles/s this is exactly the quoted 3.7 to 4.8 s, so the dry run, checksums and JPEG are not in it. Twice 4.8 s is already more than 8 s.
    
    Build 9 adds:
    - dry run with sum: 38 to 81 M cycles
    - two sums over the whole strip: 85 M
    - reading the full JPEG (1,420,032 blocks, 4.6 MB): about 248 M, measured with my own ARM kernel on the samples and scaled to the user's size
    - JPEG dry run: at least 12 to 25 M
    
    Total about 861 to 904 M cycles: main 6.3 to 8.2 s, companion 2.5 to 3.5 s. Twice the main time is 12.6 to 16.4 s.
    
    ASSUMED: the clock calibration. Memory stalls are not included, so real times can be longer.
  - Fix: Take the JPEG job out of builds 9 and 10 and log only SOF, DRI and lengths. The JPEG kernel can be tested on a computer with the NEFs from the card.
    
    Base condition 4 on the job build 10 really runs, time the diagnostic sums separately, and extend the ladder for main (for example 2 s steps up to 16 s) or set a fixed target. State the main estimate with all passes included.
- **medium**, raw-crop-design.md step 14 '15 MB needed, at least 17.9 MB there', section 9 build 10: The room for the safe copy behind the strip is only shown for ISO 12800. Noisier photos do not have it, and step B has no check for it.
  - Evidence: PROVEN: all 20 logged photos are ISO 12800, with strips of 59.6 to 62.2 MB in a capacity of 80,106,496 bytes. The 2.0x result needs 24.0% of the strip, so the copy fits only up to a strip of 64.6 MB (11.29 bits per pixel).
    
    The synthetic noisy file n400 (12.14 bits, 69.4 MB) leaves 10.7 MB but needs 16.7 MB.
    
    ASSUMED: at which real ISO the limit is reached, probably one or two stops above 12800.
  - Fix: Add to step 8: for 2.0x, strip bytes + output bytes (rounded up) must fit in the strip capacity, otherwise result 25 and the photo is saved whole with the tag. Correct the '17.9 MB' sentence to 'at ISO 12800'. Limit the build 10 test to ISO 12800 or lower and test the refusal with a high-bit strip.
- **medium**, raw-crop-design.md section 5 table and 'Lengths', step 17, section 13 point 12: The plan for the full JPEG is incomplete. Its byte count in the header is not in the edit list, and the camera's own record keeps saying 8256x5504 after the picture has become smaller.
  - Evidence: PROVEN: tag 0x202 of the first SubIFD (JPEG length) does not appear anywhere in the design. raw/build.py does change it. After build 11 it would still say about 4.6 MB for a JPEG of about 1 to 2.2 MB plus zeros. Pillow opens such a file (tested with a 2 MB zero tail), other readers are untested.
    
    Point 12 says the JPEG size was never logged. For the companion it was: wire words 46 and 47 are 8256 and 5504 in all 11 photos, RAW-only and RAW+JPEG. Words 8 and 9 hold 8288x5520 for the strip. The design leaves all these words as they are.
    
    UNKNOWN: whether image review right after the shot uses these words. Main photos do not show the size in this log.
  - Fix: Add 0x202 to the build 11 edit list. Decide explicitly whether the size words in the companion record are changed together with the JPEG, and test image review and zoom directly after the shot, not only later playback. Remove point 12 for companion photos and log the size for main.
- **low**, raw-crop-design.md section 2 'Same-length file as section 5 describes' and section 5 '84 bytes in 27 places': The files that were tested are not the files section 5 describes.
  - Evidence: PROVEN: design-tmp/layout.py never touches the term at 0x40. I rebuilt the files: it is still 63511 at both factors, while the sample NEF has 12954 at 2.0x. The 27 places are 13 size fields, 11 lens values and 3 checksums. With the term it is 28 places and 88 bytes. The pixel comparison is not affected, but nobody has tested the lens part of the described layout.
  - Fix: Add the corrected term to layout.py, rebuild, and correct the count and the wording.
- **low**, raw-crop-design.md sections 4, 6, 8 and 9: Some parts are not needed for a first version and add code or waiting time.
  - Evidence: Not needed before the stage that uses them:
    - JPEG reading and dry run in build 9 (about 30% of the job, about 40 KB of tables). Nothing uses the result until build 11.
    - The stored edit list for a second whole header (Backup). Build 10 stops itself when an exposure number comes twice, and Backup is only planned for build 12.
    - The root search for the 0x40 term, see the first finding.
    
    Worth keeping: the read-only build, two steps with a dry run, own commit word, zeroing the old tail (otherwise the removed pixels stay in the file), and the DX photo.
  - Fix: Build 9: header, lens block, strip check, strip dry run, times, wait test. Build 10: only the exposure-number stop for Backup. Add the JPEG kernel and the Backup list in the builds that need them.

Checked: Nothing was run on a camera. tcpr and probe44 are unchanged. My scripts are in w10/checkformat-tmp.

**Confirmed by my own runs**
- Geometry: 5984x3984 at (1152,768) and 4064x2704 at (2112,1408). Offsets are even, so the colour pattern stays. Margins 16/8 on all sides, aspect exactly 1.5, JPEG block edges fit (16 and 8).
- Huffman start: a separately written decoder read the original l14 strip and four cropped ones (rebuilt same-length files and both sample NEFs). Every strip ends exactly at its byte count, start values 2048, no value out of range, pixels identical to the original window. Only l14 was decoded this way, not l12 or c14.
- Zero tail: LibRaw, dcraw, exiftool, darktable (1.4x) and RawTherapee (both factors) accept the same-length l14 files. LibRaw reads the visible size 5952x3968 and 4032x2688. exiftool gives the same two remarks as for the original. When exiftool rewrites such a file it silently drops the zero tail (54.1 MB became 16.8 MB) and the result still opens in LibRaw.
- Lens scaling: exponents and all 12 constants are correct, and integer rounding differs by at most 1. The checksum is right on all blocks of l14, l12, the rebuilt l14 files, the 2.0x sample and the user's logged block. The radius constant 21.6 mm stays the same in the Nikon crop files I checked, so leaving it alone is right. The border rule for the 0x40 term fits 11 files from other Nikon bodies within 0.0009.
- JPEG crop: identical to jpegtran for l12 at both factors.
- Main and companion strips, room and sizes recomputed from the log.
- Strip check: 12 of 14 flipped bits kept the exact end and no value left the 14-bit range, so a stricter value check would not have caught them. The planned checksums are the right answer.

**Still assumed**
- Real clock speeds, memory stalls and how long the file may be held.
- That Adobe, NX Studio, Capture One, DxO, Apple and camera playback accept these sizes. The value 11 ('FX uncropped') together with a crop does not occur in the 11 Nikon headers I looked at.
- The 2.0x top offset 1408 is not a multiple of 12, the spacing of the focus rows used for the Z 7 in RawTherapee. I found no clear trace of such rows in l14 and do not count it as a defect.

**Not checked:** save path, cache view, menu, 12-bit and lossy strips with my own decoder.
