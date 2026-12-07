/*
 * aixkit: <procinfo.h> subset -- getprocs64() and the fields of struct
 * procentry64 needed by portable code (e.g. gnulib getprogname). Layout
 * measured against AIX 7.2 TL4: 5024 bytes, pi_pid at 0, pi_comm[33] at 100;
 * other fields opaque. Prototype per IBM's public getprocs documentation.
 */
#ifndef _PROCINFO_H
#define _PROCINFO_H
#include <sys/types.h>

struct procentry64 {
	pid_t pi_pid;
	char __opaque0[96];
	char pi_comm[33];
	char __opaque1[5024 - 100 - 33];
} __attribute__((__aligned__(8)));

int getprocs64(void *, int, void *, int, pid_t *, int);
#endif
