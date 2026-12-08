/*
 * aixkit: <sys/localedef.h> subset -- only the current LC_CTYPE object, as
 * used by libc++ on AIX (`__lc_ctype_ptr->obj->mask`). AIX libc exports
 * __lc_ctype_ptr. Layout facts measured against AIX 7.2 TL4: _LC_ctype_t is
 * 144 bytes with its classification-mask table pointer at offset 80; the
 * handle (24 bytes) has its `obj` member at offset 0. Everything else is opaque.
 */
#ifndef _SYS_LOCALEDEF_H
#define _SYS_LOCALEDEF_H

typedef struct _LC_ctype {
	char __opaque0[80];
	const unsigned int *mask;
	char __opaque1[56];
} _LC_ctype_t;

typedef struct _LC_ctype_objhdl {
	_LC_ctype_t *obj;
	void *__method;
	void *__reserved;
} _LC_ctype_objhdl_t;

extern _LC_ctype_objhdl_t *__lc_ctype_ptr;
#endif
