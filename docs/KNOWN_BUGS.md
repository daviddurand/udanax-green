# Known bugs in the Udanax Green sources

Rough classification of the suspected bugs that remain after the C17 port.
Each is marked in the source with a comment of the form

    /* REVIEW(c17): ... */

which has the full explanation; this file gives one line per note.  Line
numbers are where the comment starts and will drift as the code changes --
`grep -rn 'REVIEW(c17)' src headers` is authoritative.  Places that have
already been fixed carry a "Fixed:" comment instead.  Many of these bugs
are also demonstrated by "xfail" cases in the unit-test data files
(`tests/unit/data/*.txt`), which name the note they illustrate; fixing a
bug turns its xfail cases into XPASS errors until the prefix is removed.

Most of what remains needs tests before it is changed: the disk
refcount/packing code (`disk.c`, `multiloaf.c`, `corediskout.c`), the
enfilade algorithms (`ndcuts.c`, `split.c`, `recombine.c`, `edit.c`,
`retrie.c`, `correspond.c`) and the daemon's single-threaded, blocking I/O
design (`bed.c`, `socketbe.c`), which needs restructuring rather than spot
fixes.

| Category | Count |
|---|---|
| Overflow / silent truncation | 5 |
| Logic errors | 28 |
| Server robustness / security | 10 |
| Error handling / crash consistency | 11 |
| Use-after-free / leaks / stale data | 5 |
| Portability | 3 |
| Undefined arithmetic | 1 |
| Informational (not bugs) | 2 |
| **Total** | **65** |

## Overflow / silent truncation (5)

Results that need more digits than a tumbler holds (NPLACES = 11) are cut short without an error, so different values can collide.

- `src/tumble.c:591` -- silent truncation. A result that needs more than NPLACES digits (b's first digit at or beyond a's last place, or b's lower digits running past it below) is cut to NPLACES digits with no error, so two different results...
- `src/tumble.c:736` -- silent truncation when the result needs more than NPLACES digits, as in absadd().
- `src/tumble.c:844` -- silent truncation.  n.t needs one digit more than t, and when t already has NPLACES digits the addition below drops t's last digit: links 1.1.0.1.0.1.1.1.0.2.5 and ...0.2.6 (in a version of a version) both get the spa...
- `src/tumble.c:913` -- silent truncation: vstream digits that do not fit after doc.0 are dropped, so different V positions can give the same key (xfail NEW-tumble.c:overflow in tests/unit/data/tumbler.txt).
- `src/tumbleari.c:64` -- silent truncation: a stored tumbler with more than NPLACES digits (written by a build with a larger NPLACES, or corrupt data) is read as its first NPLACES digits, with no error.

## Logic errors (28)

Wrong condition, sign, variable or list manipulation; results are wrong but memory is not directly corrupted.

- `src/cashedisk.c:67` -- returns the slot index, and 0 also means "not cached", so a block that hashes to slot 0 is never found in the cache.
- `src/context.c:102` -- if c's start equals nextc's start, whereoncontext(nextc) is ONMYLEFTBORDER, which fails "< ONMYLEFTBORDER"; on the next iteration clist==nextc also gives ONMYLEFTBORDER, failing "> ONMYLEFTBORDER", and so on, so c fal...
- `src/corediskout.c:373` -- packloaf() above already stored refcount 1, so this makes the new POOM orgl's refcount 2; the single deletefullcrumandgarbageddescendents() on replacement only drops it to 1, so old orgl loaves are never freed (disk s...
- `src/corediskout.c:433` -- this passes the height-0 placeholder tempcbc, not the orgl apex just read into crum2, so the orgl's subtree is never visited and its descendants' refcounts are never decremented (disk leak).
- `src/correspond.c:50` -- the inner loop advances the 'specset' parameter itself and never resets it, so after the first ispan specset is NULL and every later ispan in ispanset is silently ignored.
- `src/correspond.c:245` -- pairset is the HEAD of the chain built by makespanpairsforispan, so pointing at its ->nextspanpair means the next iteration (and the final "*pairsetptr = NULL") overwrites the head's link, discarding every pair after ...
- `src/correspond.c:275` -- the pair widths are not clipped to the remaining iwidth - sum, so the last pair can extend beyond the ispan's width (possible over-reporting).
- `src/credel.c:118` -- several problems with this block. (1) After the post-increment reaplevel is >= 2 whenever the outer test is true, so the "Recursive grimreaper call" message can never print.
- `src/credel.c:688` -- these extra chunks lie outside zzallocbot..zzalloctop and baseallocated, so checkalloc()/lookatalloc() never see them.
- `src/disk.c:158` -- this repeats the test above, so it is dead code; the shrinking case (newlength < oldlength) never moves the following bytes, and humberput() below then writes a shorter refcount, leaving a stale byte that misaligns ev...
- `src/disk.c:168` -- sign inverted. When the refcount humber grows by (newlength - oldlength) bytes the loaf gets that much LARGER, so this should be size + newlength - oldlength.
- `src/do1.c:118` -- broken (only used by commented-out debug code): each new node is never linked from the previous one, so the copy's ->next still points into the original list and the talloc'd nodes are orphaned. copyspanset() below li...
- `src/do2.c:21` -- ISPAN items from the caller's specset are linked into the result in place, so a following VSPEC's ispans are written into that item's ->next, mutating the caller's list (doshowrelationof2versions reuses version1/versi...
- `src/edit.c:139` -- wrong offset. Swapping [c0,c1) with [c2,c3), section 1 ([c0,c1)) should move to start c0+(c3-c2)+(c2-c1), i.e. diff c3-c1, but this computes c2-c0.
- `src/granf2.c:44` -- this reads the orglstuff arm of the granstuff union before infotype is checked.
- `src/ndcuts.c:79` -- the GRAN case is only half handled.  slicecbcpm treats the crum as 2D: it never splits the text in cinfo.textstuff, and its move2dinfo punning copies just sizeof(tumbler) bytes of the GRAN cinfo union via the type2dcb...
- `src/ndcuts.c:256` -- the original note also doubted whether peeling ptr's LEFTMOST son onto a RIGHT brother keeps the enfilade ordered; newpeelcrumoffnd() recomputes the son's displacement relative to its new father, which is what nd enfi...
- `src/ndcuts.c:446` -- this sets the width in EVERY dimension to the cut offset measured in dimension 'index'.
- `src/orglinks.c:120` -- the V width is rebuilt from the I width via tumblerintdiff, which yields a single INT digit.
- `src/recombine.c:250` -- the nephew has already been adopted into me, so if makeroomonleftnd expands me leftward it adds 'base' to the nephew's cdsp as well -- and that cdsp is the very 'origin' being passed in -- so the dspsub below leaves t...
- `src/retrie.c:324` -- uses offsetptr (offset of the FIRST sibling) instead of localoffset (offset of this crum), so every bottom crum after the first in a sibling list gets the wrong totaloffset.
- `src/spanf1.c:239` -- only the FIRST spec's docisa is used as homedoc for every result below, so a multi-document specset reports wrong docs; and if the first item is an ISPANID typespan, "docisa" is read from the span's stream field via t...
- `src/spanf2.c:33` -- the loop stops before testing the LAST element (it only compares nodes that have a successor), so a link equal to the tail -- including the only element of a one-item list -- is appended again as a duplicate.
- `src/split.c:36` -- for SPAN/POOM, splitcrum peels off only ONE son (peelcrumoffnd), yet the loop then moves on to the father.
- `src/sporgl.c:20` -- the caller's ISPANID item is spliced into the result list in place, so the next "*sporglsetptr = ..." (from a following VSPECID, or the final NULL) overwrites that item's ->next and corrupts/truncates the caller's spe...
- `src/tumble.c:471` -- when cptr == aptr (an in-place add), absadd()/strongsub() have already overwritten *aptr, so the "cptr->sign = aptr->sign" that follows them copies the new sign, not the original: the sign of a negative first operand ...
- `src/tumble.c:716` -- weaksub() subtracts only b's first digit and drops the rest, so functiontumbleradd()'s |a| <= |b| mixed-sign case is wrong: 1.2 + -1.5 gives 0 (while -1.5 + 1.2 correctly gives -0.3), and -1.2 - -1.5 gives 0 instead o...
- `src/tumbleari.c:145` -- the length-of-length thresholds disagree between the encoder and decoders: humberput() uses 1 byte for values < 128, intlengthoflength() switches to 2 bytes at 127, calculatetotallength() uses "< FIRSTCHAR - 1" while ...

## Server robustness / security (10)

Problems in the network-facing daemon: denial of service, unsafe signal handling, trusting client input.

- `src/bed.c:135` -- readiness is tested on the raw fd, but requests are read through stdio (player[].inp).
- `src/bed.c:161` -- xanadu() reads the whole request with blocking stdio; a client that sends a partial request (or stalls mid-insert) hangs the server for all users.
- `src/bed.c:222` -- this handler calls stdio, writeenfilades() and exit(), none of which are async-signal-safe; it can corrupt state if the signal arrives in the middle of a request or a malloc.
- `src/get2fe.c:46` -- -- stripping bit 7 silently corrupts any 8-bit/UTF-8 text a client inserts (presumably a 7-bit-era choice).
- `src/socketbe.c:144` -- blocking read from an unauthenticated new connection inside the single-threaded server; a client that connects and sends nothing hangs every other user.
- `src/socketbe.c:157` -- getrequest()'s result is ignored (the request need not be XACCOUNT).
- `src/socketbe.c:258` -- bert open-state is keyed by the player index (connection = user) and is not moved, so a moved player's open documents are misattributed.
- `src/socketbe.c:308` -- fprintf, close and exit are not async-signal-safe; this handler should only use _exit() and write().
- `src/tumble.c:794` -- this gerror() aborts the whole process, and it is reachable from client requests: allocating an address deeper than NPLACES digits (e.g. a version of a version of a document, or a sub-account, under the default accoun...
- `src/xumain.c:108` -- 'file' is never initialized (the sprintf that named it was commented out), so garbage is appended to the shell command, then fopen()ed and unlink()ed below.

## Error handling / crash consistency (11)

Ignored failures, short reads/writes, and disk updates that a crash can leave inconsistent.

- `src/corediskout.c:135` -- refusing is only the safe minimum: a crum whose sons do not fit in one block (possible only with very long tumblers, or text crums near GRANTEXTLENGTH with long addresses) cannot be written at all; that would need spl...
- `src/disk.c:263` -- a short read (e.g. file truncated by a crash) is treated as success, leaving the tail of *loafptr uninitialized; it is then cached in the hash and may be written back to disk.
- `src/disk.c:381` -- a short write is treated as success, and the hash cache was already updated above, so the in-memory and on-disk copies can silently diverge.
- `src/disk.c:414` -- when an existing file is opened the header is not rewritten, so hasenftops stays TRUE on disk for the whole session while blocks (granf/spanf tops, refcounts, partial blocks) are modified in place.
- `src/diskalloc.c:107` -- a short read of the ~50 KB header is accepted; the rest of diskheader keeps whatever was there before.
- `src/diskalloc.c:117` -- an existing file whose header says !hasenftops (e.g. after a crash before diskallocexit(), or a short read) is silently re-initialized; initenffile() then overwrites its header, discarding all data in enf.enf without ...
- `src/diskalloc.c:154` -- only -1 is treated as failure; a short write of this ~50 KB header is accepted.
- `src/do1.c:271` -- docopyinternal()'s result is ignored, so a failed copy still reports a successful (empty) new version.
- `src/get1fe.c:249` -- parse failures are ignored, and a valid open with type NOBERTREQUIRED is reported as a failure, so doopen()'s NOBERTREQUIRED case is unreachable from the FEBE front end.  type and mode are otherwise unvalidated client...
- `src/get2.c:134` -- when inp already is stdin, EOF is never resolved: the caller loops forever and xumain spins printing "endfile"/prompts instead of exiting at end of input.
- `src/put.c:129` -- write() to the fd bypasses the stdio buffer that all other output uses, so text can appear before earlier, still-buffered fprintf output (always when outp is a pipe/file).

## Use-after-free / leaks / stale data (5)

Lifetime errors: freed or dangling memory, resource leaks, stale caches.

- `src/alloc.c:177` -- validallocthinge() is a stub that always returns 1, so this check never fires.
- `src/corediskout.c:60` -- granf/spanf->leftbroorfather are left pointing at this stack object after return (dangling if they outlive the call).
- `src/edit.c:21` -- passes the ADDRESS of the context's corecrum field (a pointer inside the typecrumcontext), not the crum itself, so freecrum operates on the context struct.
- `src/multiloaf.c:243` -- the hash-table cell unlinked here is never freed (only the ordered-table cell is freed below): one cell leaks per partial allocation in a long-running backend.
- `src/recombine.c:192` -- use-after-free / double free: takenephewnd() itself frees bro (disown + freecrum) once its last son is taken, after which this reads bro->numberofsons and then disowns and frees bro a second time.

## Portability (3)

Code that depends on word size, ABI or platform details.

- `src/bert.c:26` -- hashoftumbler() indexes primes[] by digit position up to NPLACES, so this table must have at least NPLACES entries (20 today); it would read past the end if NPLACES were raised above 20.
- `src/test.c:980` -- with DISTRIBUTION defined this function (and likewise checkwholesubtree, checkenftypes, checkthebleedingcrum) falls off the end without a return value; using the result is undefined behavior.
- `src/tumbleari.c:181` -- with XU_WORD_BITS=64 these (int) casts truncate i, so values >= 2^31 can be rejected as negative and values >= 2^32 can pass (e.g. 2^32+5 -> 5); the 5-byte encoding below then silently stores only the low 32 bits.

## Undefined arithmetic (1)

Signed overflow or invalid shifts.

- `src/tumble.c:117` -- unsigned tdigits are compared by signed subtraction through INT*.

## Informational (not bugs) (2)

Notes recording a porting decision.

- `src/disk.c:373` -- this was fseek(enffiledes, ...), but enffiledes is a Unix file descriptor, not a FILE * -- with implicit declarations that passed an int as a FILE * (a crash).
- `src/get1fe.c:155` -- was "return (getnumber(...))" from a function used as a void request handler; the result is now discarded.

