# Quake 2 on maxsdk (PS2)

id's Quake 2 (GPL) built for the PS2 with `libs/maxsdk` (clang, R5900) by `Makefile`. The
port is in `ps2/`; the engine changes are under `#ifdef __PS2__` or marked, and few:
`gl_rsurf.c` (lightmaps as brightness
textures, 2x), `gl_rmain.c` (`R_Init`'s missing `return 0`), `q_shared.c` (no
`double sqrt`), `g_items.c` (`static` that clang refuses), `snd_mem.c` (a sound's memory
sized as it is stored: 8-bit with `s_loadas8bit`; the SPU2's sounds), `snd_dma.c` and
`snd_loc.h` (the SPU2's channels, below), `snd_mix.c` (the C mixer's 8-bit volume
table `>> 3`, as the x86 assembly: id's `>> 11` mixed every 8-bit sound silent). id's `makefile` (Rhapsody) is
`makefile.rhapsody`, so that `make` finds `Makefile`.

```
make [FRAMES=n] [ARGS="+map base1"]    $(OUT)/quake2.elf (build/games/quake2)
make run                               copies the retail baseq2/pak0..2 (Q2DATA) to
                                       build/pcsx2-test/baseq2 and runs it in PCSX2
make pak                               build/pcsx2-test/baseq2/ps2snd.bin: the sounds as
                                       SPU ADPCM, ps2tex.bin: the images as paletted
                                       textures (tools/ps2conv, C, on the PC)
make convert                           CONVERT.ELF: the same converter on the PS2 (the
                                       game.ini's setup=: the user's data made there
                                       after its download or when Play finds it not made,
                                       without a screen: the shell shows the progress;
                                       ps2/<game>/ beside the game)
```

`FRAMES=n` ends the program after n drawn frames with a picture (`host:quake2.tga`) and
the test end marker; `ARGS` is added to the command line. A timedemo
(`ARGS="+set timedemo 1 +demomap demo1.dm2"`) ends the program after its result, then a
`ps2: timedemo` line (time and TLB refills a frame, swap) and with beam racing a `ps2: beam`
line (passes late or overtaken by the beam, frames shown at a strip, a field's passes);
`VMHIST=1` writes each 32 KiB page's TLB refills of the timedemo to `host:quake2.hist` and the kernel's fault log (each page made resident, and by which instruction) to `host:quake2.flt`
(`libs/maxsdk/tools/vmhist.py <map> <hist>` names them by object).

| Part | How |
|---|---|
| Textures | `ps2tex.bin` (`tools/ps2conv/tex.c`, `make pak` or CONVERT.ELF): every image of the paks the refresh loads as a texture, made as `GL_LoadPic`, `GL_Upload8` and `GL_Upload32` make it (a skin's flood fill, the sides made powers of two by `GL_ResampleTexture`, the levels by `GL_MipMap`), as T8: the walls of the game's palette as its indices (exact), the others with a palette of their own (exact up to 256 colours, else Wu's quantizer and k-means as Quake III's, opaque and transparent texels with entries of their own: the skins about 51 dB and more of the refresh's CT32, the sky 57 dB where libgl's CT16 was 42); the pictures (`pics/`) not scaled but at the top left of a larger texture (`conback.pcx` 320 x 240 as it is, where the refresh made it 256 x 256; `image_t`'s `sh`, `th`). The game maps it and takes an image from it before its file (`ref_gl/gl_image.c`'s `PS2_LoadTex`, libgl's `mxgl_TexImageMapped`): nothing is decoded, scaled or mipmapped as a level loads, and a texture's upper levels are read from the file, given up without a write when memory is short. A texture's own palette is stored without `GL_LightScaleTexture`, which the game does to it (`gl_intensity`, the gamma). `demo1.dm2` in 1080i: 56.1 fps (53.2 without it), the level loads about 3 s sooner, the swap a third |
| Refresh | `ref_gl` on `libs/libgl`: `ps2/qgl_ps2.c` (the `qgl*` pointers, made from `qgl.h`), `ps2/glimp_ps2.c`; lightmaps in colour (the Video menu's light, `gl_ps2colorlight 1`, the default: libgl's `mxgl_color_light` draws their pass a channel at a time, three passes; with beam racing, or 0, brightness textures the GS multiplies by, `Cd * As`, up to 2x: monochrome); the textures at full size in every mode, their top levels left out only while GS memory overflows or the swap file is read (`gl_ps2texquality -1`, libgl's `MXGL_TEX_AUTO`; 0, 1, 2: that many levels always; `gl_ps2texlimits 120,80,30`) |
| Modules | `game/` and `ref_gl/` each linked into one object, symbols local but `GetGameAPI` / `GetRefAPI` (`game_` / `ref_` in front); `Sys_GetGameAPI` and `VID_Init` call them |
| Memory | maxsdk's virtual memory: `malloc` in up to 128 MiB, paged to the system's swap file; `Hunk_Begin` takes what it is asked for (pages not used are not touched, as Linux's `mmap`), `Hunk_End` gives the rest back (realloc in place); the files a load reads (`FS_LoadFile`) in a heap of pages of their own, whose freed pages go back without a write to the swap file, not in the zone's `malloc` (as Quake III's temp memory: `demo1.dm2` in 1080i 55.5 -> 57.4 fps, no swap writes while the map loads, 4 swap ins of 17 in the demo); built into VM (an MXOS program, started by the kernel), only maxsdk, libc and libgl in physical memory; libgl's pinned memory (what the GS reads by DMA) taken from the frames as needed, the textures' larger levels pageable; stack 1 MiB. In PCSX2 only on the EE interpreter (`PCSX2_EE=interp`) |
| Files | stdio on the IOP file server (`host:`), `ps2/ps2_file.c`; `+set basedir host:` |
| Sound | the SPU2's voices (`ps2/snddma_ps2.c`, as Quake's and Quake III's): `snd_dma.c` keeps its channels (the playsounds, the entities' looping sounds merged by sound) and they go to maxsdk's sound channels (`mx/snd.h`, mxsnd on the IOP) once a frame, in place of the mixer. A sound is SPU ADPCM at its own rate (16 bytes for 28 samples): `ps2snd.bin`'s, which the game maps (its pages read from the file when first touched and given up without a write), copied into SPU RAM (1.8 MiB) when it first plays (the short ones while the level loads, the others by a thread beside the game), those used longest ago leaving it when it is full. `make pak` or CONVERT.ELF makes `ps2snd.bin` (`tools/ps2conv`: every .wav of the paks); the game takes `ps2/<game>/ps2snd.bin` next to it, else `<basedir>/<game>/ps2snd.bin`. Without it (`s_ps2hw 1`, the default) id's mixer (`client/snd_dma.c`, `snd_mix.c`) at `s_khz` (11025 Hz by default) 16-bit stereo into a ring, sent to mxsnd's PCM stream; `s_ps2hw 2`: the SPU2's voices all the same, each sound encoded as the level loads (about 60 ms a second of sound: 11 s for base2), `s_ps2hw 0`: the mixer. The cinematics' sound goes into the PCM stream. `demo1.dm2`: as fast as the mixer (54.1-54.5 fps in 1080i) |
| Network | loopback only (`ps2/net_ps2.c`) |
| Input | pad 0: d-pad arrows, left stick moves, right stick turns, R1 attack (CTRL), X jump (Enter in menus), R3 crouch, O use item (back in the menus and the console), START menu, L3 + R3 (both sticks pressed) the counters on/off, SELECT TAB; square, triangle, R2, L1, L2 are AUX2..6 (bind them) |

Not done: CD audio (null driver), cinematics are decoded but not tested,
`Sys_FindFirst` (no save game list), network play. The textures of a room do not all fit
in GS memory: they are copied in again each frame (`gl_picmip 1` avoids it).

## Video mode

The Video menu sets the mode, `vid_ps2mode` (kept in the config): `auto` (the default) is the
system's, MXOS's `video.mode`, drawn as the system draws (the shell's beam racing and colour
depth: libgl's `MXGL_SYSTEM`); the others are the modes MXOS allows on this TV
(`video.allowed`: `480i`, `480p`, `720p`, `1080i`, ...), by name. Apply starts the refresh
again (`VID_CheckChanges`, as id's `vid_restart`): the mode is set as it starts
(`ps2/glimp_ps2.c`), and its textures and models are loaded again.

- 720 and 1080 lines: the game's window is 960 x 540 (its 2D twice as large), drawn on the
  whole screen. A room's textures do not all fit in GS memory at full size (1.8 MiB even as
  8-bit): libgl leaves their top level out while they refill (`MXGL_TEX_AUTO`).
- Beam racing (libgl's `MXGL_BEAM`, the system's `video.beam`): one buffer of a field's lines,
  drawn in strips just ahead of the beam every field, a frame shown from the next strip on
  (libgl's `mxgl_beam_tune`: `demo1.dm2` in 1080i 53.7 fps on a SCPH-90006, 2026-11-29,
  50.4 with a frame a field). In
  the TV's mode it leaves 3.6 MiB of GS memory for textures (without: 1.8, PAL 1.5), so a
  room's fit at full size. 24-bit colour with it (`video.depth 32`).

On the PS2 (2026-10-31, the 1080i-only build before the switch): `demo1.dm2` at 60 to 62
fps, a few seconds of the fight at 55 to 58; no pass late. World polygons go through
`mxgl_DrawPolygon`, opaque models through `mxgl_DrawGlCmds`, translucent ones through
`mxgl_MultiDraw` (`ref_gl/gl_mesh.c`), particles as one vertex array, the BSP walk passes
the frustum planes down; `GL_FindImage` has a name cache, the palette goes to libgl
after the intensity and gamma tables (`ref_gl/gl_image.c`). `make PROF=1` profiles the
second half of a `FRAMES` run; `PROF=<t>` (ms) the game time t .. t + 1 s (a demo's, the
same in every run; `ps2: frame` lines show it), and ends there.
