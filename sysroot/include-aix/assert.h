#include <features.h>

#undef assert

#ifdef NDEBUG
#define	assert(x) (void)0
#else
/* AIX: libc reports failed assertions via __assert_c99 (aixkit). */
#define assert(x) ((void)((x) || (__assert_c99(#x, __FILE__, __LINE__, __func__),0)))
#endif

#if __STDC_VERSION__ >= 201112L && !defined(__cplusplus)
#define static_assert _Static_assert
#endif

#ifdef __cplusplus
extern "C" {
#endif

_Noreturn void __assert_c99 (const char *, const char *, int, const char *);

#ifdef __cplusplus
}
#endif
