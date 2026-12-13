/* aixlibc: aclx* — AIX's extended ACL API (missing-exports plan,
 * Task 4 / wave 3).
 *
 * Who imports the quartet (usage analysis §2 #52-55): usr/bin/crontab
 * imports aclx_convert/aclx_get/aclx_gettypes/aclx_put from
 * libc.a(shr_64.o) (measured on crontab's loader section). The open
 * sysroot headers carry no acl.h; the prototypes and the
 * acl_type_t/acl_types_list_t types below are hand-declared to AIX
 * 7.2's <acl.h> (private reference; names, signatures and types are
 * interface facts).
 *
 * Why ENOSYS stubs: on AIX these four wrap the kernel VFS ACL
 * interface — the __statxacl/__chxacl/__aclxcntl system calls (the
 * same <acl.h> declares them; libc/unix.imp imports all of them from
 * /unix and this libc re-exports them SV3264, so the plumbing exists
 * at the import layer). But there is no honest implementation path
 * on this branch: libc has no internal declaration for calling them
 * (no kernel.h entry — the K() kernel-call machinery does not carry
 * them), aixemu's kernel layer does not implement them (they resolve
 * to the no-op stubs, so any wrapper would be unverifiable here), and
 * the kernel-side calling convention and return semantics are
 * undocumented on this host. The ACL binary formats (AIXC/NFS4) are
 * defined in <acl.h>, but with no kernel interface to fetch or store
 * ACLs there is nothing to convert end-to-end. TODO #4 allows ENOSYS
 * where behaviour is undocumented; *(assumed)*: the error convention
 * is -1 with errno ENOSYS (the wave-1 _B1_load convention), arguments
 * ignored, output buffers untouched. If the kernel ACL surface is
 * ever wired up (kernel.h declarations + ABI facts), these four are
 * the place to build the real wrappers. crontab's load gate (Task 7)
 * is unaffected — import resolution is all it needs.
 */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/* Hand-declared per AIX 7.2 <acl.h> (private reference; see header). */
#define MAX_ACL_TYPE_LEN 8
#define MAX_ACL_TYPES 16
typedef union _acl_type_t {
	char acl_type[MAX_ACL_TYPE_LEN]; /* string form */
	uint64_t u64;                    /* number form */
} acl_type_t;
typedef struct _acl_types_list_t {
	uint32_t num_entries;
	uint32_t pad; /* keeps the layout the same for 32- and 64-bit apps */
	acl_type_t entries[MAX_ACL_TYPES];
} acl_types_list_t;

int aclx_get(char *path, uint64_t ctl_flags, acl_type_t *acl_type, void *acl,
    size_t *acl_sz, mode_t *mode_info)
{
	(void)path;
	(void)ctl_flags;
	(void)acl_type;
	(void)acl;
	(void)acl_sz;
	(void)mode_info;
	errno = ENOSYS;
	return -1;
}

int aclx_put(char *path, uint64_t ctl_flags, acl_type_t acl_type, void *acl,
    size_t acl_sz, mode_t mode_info)
{
	(void)path;
	(void)ctl_flags;
	(void)acl_type;
	(void)acl;
	(void)acl_sz;
	(void)mode_info;
	errno = ENOSYS;
	return -1;
}

int aclx_gettypes(char *path, acl_types_list_t *types, size_t *types_sz)
{
	(void)path;
	(void)types;
	(void)types_sz;
	errno = ENOSYS;
	return -1;
}

int aclx_convert(void *acl_in, size_t in_sz, acl_type_t from, void *acl_out,
    size_t *out_sz, acl_type_t to, char *buf)
{
	(void)acl_in;
	(void)in_sz;
	(void)from;
	(void)acl_out;
	(void)out_sz;
	(void)to;
	(void)buf;
	errno = ENOSYS;
	return -1;
}
