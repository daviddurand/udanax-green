/*
 * covexit.c -- for 'make coverage' only (COVERAGE=1): the unit-test drivers
 * run every case in a forked child that ends with _exit(), which skips the
 * profile runtime's exit handler, so a child's counts would be lost.  The
 * coverage build compiles everything with -D_exit=xucov_exit, and this
 * writes the child's counts before ending it (merged into the program's
 * profile, LLVM_PROFILE_FILE with %m; a child inherits its parent's counts
 * at the fork, so counts are inflated, but what ran and what did not is
 * right).  A child that aborts -- an 'abort' case or a crash -- still writes
 * nothing.
 */
#include <unistd.h> /* declares xucov_exit(), under the macro */

#undef _exit
extern _Noreturn void _exit(int status);
extern _Noreturn void xucov_exit(int status);
extern int __llvm_profile_write_file(void);

_Noreturn void xucov_exit(int status) {
    (void)__llvm_profile_write_file();
    _exit(status);
}
