/* sys_ps2.c: the system layer of Quake 2 on maxsdk: main, time, the hunk
   (malloc, then the unused end given back), files (stdio on host: through
   ps2_file.c), the game module linked in (game_GetGameAPI: game/ linked
   into one object, Makefile), errors. */

#include <mx/mx.h>
#include <mx/frame.h>
#include <mx/hires.h>
#include <mx/prof.h>
#include <mx/vcache.h>
#include <mx/sif.h>
#include <mx/vm.h>
#include <mxgl.h>

#include "../qcommon/qcommon.h"

void mx_exit(int status) __attribute__((noreturn));

/* frames to run before the program ends by itself (0: never) with a
   picture, and more of the command line; set by the Makefile */
#include "runcfg.h"

int ps2_cl_time(void);

/* ---- the console and errors ---------------------------------------------- */

void Sys_ConsoleOutput(char *string) {
	char line[1024];
	int n = 0;
	for (; *string && n < (int)sizeof line - 1; string++)
		line[n++] = *string & 0x7f; /* Quake's high-bit characters as plain ones */
	line[n] = 0;
	mx_printf("%s", line);
}

void Sys_Error(char *error, ...) {
	va_list ap;
	char text[1024];
	va_start(ap, error);
	vsnprintf(text, sizeof text, error, ap);
	va_end(ap);
	mx_printf("Sys_Error: %s\n", text);
	mx_exit(1);
}

void Sys_Quit(void) {
	mx_printf("Sys_Quit\n");
	mx_exit(0);
}

char *Sys_ConsoleInput(void) { return NULL; }
void Sys_AppActivate(void) {}
void Sys_CopyProtect(void) {}
char *Sys_GetClipboardData(void) { return NULL; }
void Sys_Init(void) {}

/* ---- time ------------------------------------------------------------------ */

int curtime;

int Sys_Milliseconds(void) {
	static u32 last, high;
	static u64 base;
	u32 c = mx_count();
	if (c < last)
		high++;
	last = c;
	u64 t = (u64)high << 32 | c;
	if (!base)
		base = t;
	curtime = (int)((t - base) / (MX_EE_HZ / 1000));
	return curtime;
}

/* ---- the hunk: as much as asked for (virtual memory: the pages not
   used are never touched, as Linux's mmap), each allocation zeroed,
   Hunk_End gives the rest back (realloc to the size used, in place) ------ */

static byte *membase;
static int maxhunksize, curhunksize;
int ps2_hunk_bytes; /* the hunks' bytes in use, for the timedemo's report */

void *Hunk_Begin(int maxsize) {
	maxhunksize = maxsize;
	curhunksize = 0;
	membase = malloc(maxhunksize + 32);
	if (!membase)
		Sys_Error("Hunk_Begin: no memory for %d bytes", maxsize);
	*(int *)membase = maxhunksize;
	return membase + 32;
}

void *Hunk_Alloc(int size) {
	size = (size + 31) & ~31;
	if (curhunksize + size > maxhunksize)
		Sys_Error("Hunk_Alloc overflow (%d of %d)", curhunksize + size, maxhunksize);
	byte *buf = membase + 32 + curhunksize;
	curhunksize += size;
	/* zeroed, as id's (mmap, VirtualAlloc): ref_gl leaves fields 0 that it
	   never sets (a polygon's chain); a hunk again after a refresh restart
	   (Video's apply) is memory freed before, not new zeroed pages */
	memset(buf, 0, size);
	return buf;
}

int Hunk_End(void) {
	/* in place: libmxc's realloc frees the end of a block it shrinks */
	if (realloc(membase, curhunksize + 32) != membase)
		Sys_Error("Hunk_End: the block moved");
	((int *)membase)[1] = curhunksize;
	ps2_hunk_bytes += curhunksize;
	return curhunksize;
}

void Hunk_Free(void *base) {
	if (base) {
		ps2_hunk_bytes -= ((int *)((byte *)base - 32))[1];
		free((byte *)base - 32);
	}
}

/* ---- files -------------------------------------------------------------------- */

void Sys_Mkdir(char *path) { mx_fio_mkdir(path, 0777); }
char *Sys_FindFirst(char *path, unsigned musthave, unsigned canthave) { return NULL; }
char *Sys_FindNext(unsigned musthave, unsigned canthave) { return NULL; }
void Sys_FindClose(void) {}

char *strlwr(char *s) {
	for (char *p = s; *p; p++)
		if (*p >= 'A' && *p <= 'Z')
			*p += 'a' - 'A';
	return s;
}

/* ---- the game module ------------------------------------------------------------ */

void *game_GetGameAPI(void *import);

void Sys_UnloadGame(void) {}
void *Sys_GetGameAPI(void *parms) { return game_GetGameAPI(parms); }

/* ---- the timedemo's memory counters ------------------------------------------- */

/* At a timedemo's end: its TLB refills (all, of code) and swap ins a frame;
   VMHIST=1 (PS2_VMHIST): also each 32 KiB page's refills in host:quake2.hist
   ("<address> <count>" a line, maxsdk's tools/vmhist.py names them by the map) */
static struct mx_vm_stats td_vm;
static struct mx_hires_stats td_hs;
static struct mx_frame_stats td_fs;
static struct mx_vcache_stats td_vc;
static u32 td_ms; /* the clock's ms: the cycle counter's 32 bits last 14.6 s */

static struct mx_vm_stats start_vm; /* at main's start: the load's paging */

void ps2_timedemo_begin(void) {
	mx_vm_stats(&td_vm);
	/* from the program's start to the timedemo's (the engine, the map) */
	mx_printf("\nps2: before the timedemo: %d ms; swap ins %u, outs %u, file ins %u, zero fills %u, drops %u\n",
	          Sys_Milliseconds(), td_vm.swap_ins - start_vm.swap_ins, td_vm.swap_outs - start_vm.swap_outs,
	          td_vm.file_ins - start_vm.file_ins, td_vm.zero_fills - start_vm.zero_fills, td_vm.drops - start_vm.drops);
	td_hs = mx_hires_stats, td_fs = mx_frame_stats;
	mx_vcache_stats(&td_vc);
	if (PS2_VMHIST) {
		mx_vm_refill_hist(NULL, 0);
		mx_vm_trace_restart(); /* the kernel's fault log: each page made resident, and by what */
	}
	td_ms = (u32)Sys_Milliseconds();
}

static void ps2_timedemo_end(int frames, const char *hist) {
	u32 ms = (u32)Sys_Milliseconds() - td_ms;
	struct mx_vm_stats s;
	mx_vm_stats(&s);
	if (frames < 1)
		frames = 1;
	u32 r = s.refills - td_vm.refills, ri = s.refills_i - td_vm.refills_i;
	mx_printf("ps2: timedemo %d frames, %u us a frame; TLB refills %u a frame (%u of code), "
	          "about %u%% of the time; swap ins %u, outs %u, file ins %u, zero fills %u, drops %u\n",
	          frames, ms * 1000 / (u32)frames, r / (u32)frames, ri / (u32)frames,
	          ms ? (u32)((unsigned long long)r * MX_VM_REFILL_CYCLES / 2949 / ms) : 0,
	          s.swap_ins - td_vm.swap_ins, s.swap_outs - td_vm.swap_outs, s.file_ins - td_vm.file_ins,
	          s.zero_fills - td_vm.zero_fills, s.drops - td_vm.drops);
	/* the pool's frames: free, pinned memory (libgl's, the heaps) */
	mx_printf("ps2: memory: %u frames, %u free, %u as pinned memory; %u VM pages pinned\n",
	          s.frames, s.free_frames, s.pinned_frames, s.pinned);
	{
		extern int z_bytes;
		void *mx_sbrk(int incr);
		mx_printf("ps2: memory: VM in use up to %u KB; the hunks %u KB, the zone %u KB\n",
		          (unsigned)((u8 *)mx_sbrk(0) - (u8 *)mx_vm_base()) / 1024, ps2_hunk_bytes / 1024, z_bytes / 1024);
	}
	/* the texture cache (GS memory): misses (an upload), entries evicted for
	   room, textures placed from their tail as their head was not in memory
	   (drawn coarser until the pager has it) and placed whole again since */
	{
		struct mx_vcache_stats v;
		mx_vcache_stats(&v);
		mx_printf("ps2: textures: %u lookups, %u misses, %u evicted; %u drawn from the tail (head not in "
		          "memory), %u whole again\n",
		          v.hits + v.misses - td_vc.hits - td_vc.misses, v.misses - td_vc.misses, v.evicted - td_vc.evicted,
		          v.proxies - td_vc.proxies, v.upgrades - td_vc.upgrades);
	}
	/* beam racing's passes (mxgl_beam_tune): late (left out), overtaken by
	   the beam (shown half drawn), records shown (at a strip's pass); the
	   EE's waits for a record (the back buffer) and for ring space */
	const struct mx_hires_stats *h = &mx_hires_stats;
	if (h->fields != td_hs.fields)
		mx_printf("ps2: beam %u fields, %u passes: %u late, %u overtaken; %u records shown (%u at a strip); "
		          "waits for a record %u ms, for the ring %u ms\n",
		          h->fields - td_hs.fields, h->passes - td_hs.passes, h->late - td_hs.late, h->over - td_hs.over,
		          h->shown - td_hs.shown, h->shown_mid - td_hs.shown_mid,
		          (mx_frame_stats.wait_buffer - td_fs.wait_buffer) / (MX_EE_HZ / 1000),
		          (mx_frame_stats.wait_ring - td_fs.wait_ring) / (MX_EE_HZ / 1000));
	if (h->fields != td_hs.fields) {
		/* the passes of a field together, from each strip's mean (the
		   VU1 and GS side of a frame: a field is 16.7 ms) */
		u32 field_us = 0, longest = 0;
		for (u32 k = 0; k < mx_hires_passes(); k++) {
			u32 n = h->pass_n[k] - td_hs.pass_n[k];
			field_us += n ? (h->pass_sum_us[k] - td_hs.pass_sum_us[k]) / n : 0;
			longest = h->pass_us[k] > longest ? h->pass_us[k] : longest;
		}
		mx_printf("ps2: beam %u strips, a field's passes %u us on average, the longest pass %u us\n",
		          mx_hires_passes(), field_us, longest);
	}
	if (!PS2_VMHIST)
		return;
	static struct mx_vm_hot hot[256];
	static char text[256 * 24];
	FILE *f = fopen(hist, "w");
	u32 pages = 0;
	for (;;) {
		int k = mx_vm_refill_hist(hot, 256), len = 0;
		if (k <= 0)
			break;
		for (int i = 0; i < k; i++)
			len += sprintf(text + len, "%08x %u\n", (unsigned)hot[i].va, (unsigned)hot[i].count);
		pages += (u32)k;
		if (f)
			fwrite(text, 1, (size_t)len, f);
		if (k < 256)
			break;
	}
	if (f)
		fclose(f);
	mx_printf("ps2: %u pages had TLB refills (%s: each page's)\n", pages, hist);
	mx_printf("ps2: %d page faults (quake2.flt: the kernel's fault log)\n", mx_vm_trace_save("quake2.flt"));
}

/* cl_main.c's CL_Disconnect, after a timedemo's result: the program ends
   (as Quake 1's: a run with ARGS="+set timedemo 1 +demomap demo1.dm2"
   needs no FRAMES) */
void ps2_timedemo_done(int frames) {
	ps2_timedemo_end(frames, "quake2.hist");
	mx_exit(0);
}

/* ---- main ------------------------------------------------------------------------- */

/* commands of the user's on the command line (PS2_ARGS, or the program's own
   arguments but +set): the line's settings above are always there, so
   without this Quake 2 would never start its default, d1 (the intro and the
   first unit: common.c) */
int ps2_user_commands;


int main(int argc, char **argv) {
	mx_vm_stats(&start_vm);
	/* the command line: Quake 2's settings for the PS2, then PS2_ARGS */
	static char line[512] = "quake2 +set vid_ref gl "
	                        "+set gl_texturemode GL_LINEAR_MIPMAP_LINEAR "
	                        /* the textures as they are (libgl keeps those of
	                           the shared palette as indices: exact), not
	                           through 16to8.dat; one texture unit (the world's
	                           polygons queue in libgl, faster than two units) */
	                        "+set gl_ext_palettedtexture 0 "
	                        "+set gl_ext_multitexture 0 "
	                        /* after config.cfg (not +set: that comes before it) */
	                        "+joy_deadzone 0.22 +joy_curve 2 +joy_yawspeed 215 +joy_pitchspeed 145 " PS2_ARGS;
	static char *args[64];
	int n = 0;
	for (char *p = strtok(line, " "); p && n < 63; p = strtok(NULL, " "))
		args[n++] = p;
	/* then the program's own: the shell's args= of game.ini, e.g.
	   "+set basedir ../DATA/quake2" (game.ini's data=); without it the
	   game's directory, "." */
	ps2_user_commands = strchr(PS2_ARGS, '+') != 0;
	for (int i = 1; i < argc && n < 63; i++) {
		if (argv[i][0] == '+' && strcmp(argv[i], "+set"))
			ps2_user_commands = 1;
		if (!strcmp(argv[i], "+set"))
			for (int k = 0; k < 2 && i + 1 < argc && n < 62; k++)
				args[n++] = argv[i++]; /* +set and its name: the value below */
		args[n++] = argv[i];
	}
	mx_printf("Quake 2 on maxsdk: virtual memory %s\n", mx_vm_active() ? "on" : "off");
	Qcommon_Init(n, args);

	int oldtime = Sys_Milliseconds(), frames = 0;
	for (;;) {
		int newtime, time;
		do {
			newtime = Sys_Milliseconds();
			time = newtime - oldtime;
		} while (time < 1);
		Qcommon_Frame(time);
		oldtime = newtime;
		/* frames: those drawn (Qcommon_Frame also runs without drawing) */
		if ((int)mx_gs.frames == frames)
			continue;
		frames = (int)mx_gs.frames;
		if (frames % 60 == 0)
			mx_printf("ps2: frame %d at %d ms, game time %d ms\n", frames, newtime, ps2_cl_time());
#if PS2_PROF == 1
		/* the profile of the second half of the run */
		if (PS2_FRAMES && frames == PS2_FRAMES / 2)
			mx_prof_start(2000);
#elif PS2_PROF
		/* PROF=t: the profile of the game time t .. t + 1 s (a demo's is
		   the same in every run), then the end */
		{
			static int prof_on;
			int gt = ps2_cl_time();
			if (!prof_on && gt >= PS2_PROF && gt < PS2_PROF + 1000)
				mx_prof_start(2000), prof_on = 1;
			if (prof_on == 1 && gt >= PS2_PROF + 1000) {
				mx_prof_stop();
				mx_prof_report(4000);
				prof_on = 2;
				mx_exit(0);
			}
		}
#endif
		/* SHOT=n: the timedemo's frame n, then the end */
		if (PS2_SHOT) {
			int ps2_cl_timedemo_frames(void);
			if (ps2_cl_timedemo_frames() >= PS2_SHOT) {
				int r = mxgl_screenshot("quake2.tga");
				mx_printf("ps2: the timedemo's frame %d, picture quake2.tga: %d\n", ps2_cl_timedemo_frames(), r);
				mx_exit(0);
			}
		}
		if (PS2_FRAMES && frames >= PS2_FRAMES) {
#if PS2_PROF == 1
			mx_prof_stop();
			mx_prof_report(4000);
#endif
			int r = mxgl_screenshot("quake2.tga");
			mx_printf("ps2: %d frames, picture quake2.tga: %d\n", frames, r);
			mx_exit(0);
		}
	}
	return 0;
}

/* ---- libc odds ---------------------------------------------------------------------- */

#include <sys/stat.h>
mode_t umask(mode_t mask) { return 0; }
