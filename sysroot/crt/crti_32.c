/* crti_32.o: clang's 32-bit AIX driver links this after crt0.o. With IBM ld
 * it cooperates with -bcdtors; aixkit's aix-ld handles constructors itself
 * via -binitfini, so this object is intentionally empty. */
typedef int aixkit_crti_32_unused;