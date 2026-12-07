/* crti_64.o: clang's AIX driver links this after crt0_64.o. With IBM ld it
 * cooperates with -bcdtors; aixkit's aix-ld handles constructors itself via
 * -binitfini, so this object is intentionally empty. */
typedef int aixkit_crti_unused;
