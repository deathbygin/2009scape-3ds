// Checks whether "the GPU has finished" is true when the library says so. The library hands the GPU several jobs at
// once and then only counts the "something finished" signals, without checking which job each one belongs to. If
// that count ever runs ahead, the game would carry on while the GPU was still drawing. This counts the signals
// itself, compares them with the jobs handed over, and asks the system whether the GPU is busy. It only logs.

#define GPU_SYNC_LOG_LIMIT 40
#define GPU_SYNC_BUSY_REG 0x400034     // the GPU's own busy flags
#define GPU_SYNC_BUSY_MASK 0xCC000000u // fill units, copy to screen, drawing
#define GPU_SYNC_CALIB_FRAME 120

// The library's job list is the first thing in its private state, laid out as libctru's public queue type.
extern gxCmdQueue_s __C3D_Context;

static volatile long gpuSyncEvents[7]; // by signal: fill 0, fill 1, two screen refreshes, copy, draw, transfer
static long gpuSyncSubmitted = 0, gpuSyncFrames = 0, gpuSyncLastDelta = 0, gpuSyncDeltaChanges = 0, gpuSyncBusyAtIdle = 0;
static u32 gpuSyncAfterEnd = 0;
static bool gpuSyncOn = false;

static void gpuSyncEvent(void* which) {
	gpuSyncEvents[(int)(intptr_t)which]++;
}

static u32 gpuSyncBusy(void) {
	u32 value = 0;
	if (R_FAILED(GSPGPU_ReadHWRegs(GPU_SYNC_BUSY_REG, &value, 4))) return 0xFFFFFFFFu;
	return value;
}

// Called once, when the GPU is known to be idle and nothing is queued.
static void gpuSyncStart(void) {
	static const GSPGPU_Event WATCHED[5] = {GSPGPU_EVENT_PSC0, GSPGPU_EVENT_PSC1, GSPGPU_EVENT_PPF, GSPGPU_EVENT_P3D, GSPGPU_EVENT_DMA};
	for (int i = 0; i < 5; i++) gspSetEventCallback(WATCHED[i], gpuSyncEvent, (void*)(intptr_t)WATCHED[i], false);
	gpuSyncOn = true;
}

// The signals that the library counts as a job finishing.
static long gpuSyncCounted(void) {
	return gpuSyncEvents[GSPGPU_EVENT_PSC0] + gpuSyncEvents[GSPGPU_EVENT_PPF] + gpuSyncEvents[GSPGPU_EVENT_P3D] + gpuSyncEvents[GSPGPU_EVENT_DMA];
}

// Called right after a frame begins, which is when the library says the GPU has finished everything.
static void gpuSyncIdle(void) {
	if (!gpuSyncOn) return;
	gpuSyncFrames++;
	u32 busy = gpuSyncBusy();
	long delta = gpuSyncCounted() - gpuSyncSubmitted;
	char line[200];
	if (gpuSyncFrames == GPU_SYNC_CALIB_FRAME + 1) {
		// Shows what the busy flags read on this console while drawing and while idle, so the lines below can be trusted.
		snprintf(line, sizeof(line), "gpu_sync calib busy_while_drawing=%08lX busy_at_idle=%08lX", (unsigned long)gpuSyncAfterEnd, (unsigned long)busy);
		logLine(line);
	}
	bool stillBusy = busy != 0xFFFFFFFFu && (busy & GPU_SYNC_BUSY_MASK);
	if (stillBusy) gpuSyncBusyAtIdle++;
	bool changed = delta != gpuSyncLastDelta;
	if (changed) gpuSyncDeltaChanges++;
	// The busy flags read the same while drawing and while idle on real hardware, so they are only counted, not logged.
	if (changed && gpuSyncDeltaChanges <= GPU_SYNC_LOG_LIMIT) {
		snprintf(line, sizeof(line), "gpu_sync MISMATCH ahead=%ld was=%ld busy=%08lX fill0=%ld fill1=%ld copy=%ld draw=%ld dma=%ld jobs=%ld frame=%ld up_min=%d",
			delta, gpuSyncLastDelta, (unsigned long)busy, gpuSyncEvents[GSPGPU_EVENT_PSC0], gpuSyncEvents[GSPGPU_EVENT_PSC1], gpuSyncEvents[GSPGPU_EVENT_PPF],
			gpuSyncEvents[GSPGPU_EVENT_P3D], gpuSyncEvents[GSPGPU_EVENT_DMA], gpuSyncSubmitted, gpuSyncFrames, minutesSinceBoot());
		logLine(line);
	}
	gpuSyncLastDelta = delta;
}

// Called right after a frame ends, when its jobs have just been handed to the GPU.
static void gpuSyncEnd(void) {
	if (!gpuSyncOn) return;
	gpuSyncSubmitted += __C3D_Context.numEntries;
	if (gpuSyncFrames == GPU_SYNC_CALIB_FRAME) gpuSyncAfterEnd = gpuSyncBusy();
}

static void gpuSyncReport(const char* when) {
	char line[200];
	snprintf(line, sizeof(line), "gpu_sync %s on=%d frames=%ld ahead=%ld changes=%ld busy_at_idle=%ld busy_now=%08lX fill0=%ld fill1=%ld copy=%ld draw=%ld dma=%ld jobs=%ld",
		when, gpuSyncOn, gpuSyncFrames, gpuSyncCounted() - gpuSyncSubmitted, gpuSyncDeltaChanges, gpuSyncBusyAtIdle, (unsigned long)gpuSyncBusy(),
		gpuSyncEvents[GSPGPU_EVENT_PSC0], gpuSyncEvents[GSPGPU_EVENT_PSC1], gpuSyncEvents[GSPGPU_EVENT_PPF], gpuSyncEvents[GSPGPU_EVENT_P3D],
		gpuSyncEvents[GSPGPU_EVENT_DMA], gpuSyncSubmitted);
	logLine(line);
}
