/* Copyright (C) 2026, The AROS Development Team. All rights reserved.
 * The client's counters, readable by any program as a telemetry object
 * ("VirGL client counters", hidd.telemetry): what is open now, what was
 * sent, how the host answered and what was released after programs ended.
 * All counters run from the start of the driver and are never reset; the
 * "Driver started" entry tells two runs apart. They count only what the
 * guest sees: a command handed to the host is not work the GPU finished,
 * and nothing here is about host GPU load or host memory. */
#ifndef AROS_VIRGL_TELEMETRY_H
#define AROS_VIRGL_TELEMETRY_H
#include <exec/types.h>
struct avgl_counters {
    volatile ULONG contexts_live, resources_live;
    volatile ULONG host_waits;      /* the watcher said "waiting for the host" */
    volatile ULONG host_stops;      /* a command was given up on */
    volatile ULONG late_replies;    /* the host answered after a reported wait */
    volatile ULONG open_failures;   /* a program could not get a VirGL context */
    volatile ULONG fallbacks;       /* a program got softpipe instead */
};
extern struct avgl_counters avgl_counters;
/* Plain increments; nothing waits for them, a lost count under a race is
 * acceptable for a diagnostic. */
#define AVGL_COUNT(f)   __atomic_fetch_add(&avgl_counters.f,1,__ATOMIC_RELAXED)
#define AVGL_UNCOUNT(f) do{ if(avgl_counters.f) __atomic_fetch_sub(&avgl_counters.f,1,__ATOMIC_RELAXED); }while(0)
struct virglstaticdata;
/* Creates the telemetry object once; safe to call again (from the first
 * screen when telemetry.hidd was not there at driver start). */
void avgl_telemetry_start(struct virglstaticdata *sd);
void avgl_telemetry_stop(struct virglstaticdata *sd);
#endif
