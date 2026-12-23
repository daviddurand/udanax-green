# Known bugs in the Udanax Green sources

Rough classification of the suspected bugs that remain after the C17 port.
Each is marked in the source with a comment of the form

    /* REVIEW(c17): ... */

which has the full explanation; this file gives one line per note.  Line
numbers are where the comment starts and will drift as the code changes --
`grep -rn 'REVIEW(c17)' src headers` is authoritative.  Places that have
already been fixed carry a "Fixed:" comment instead.

Most of what remains needs tests before it is changed: the disk
refcount/packing code (`disk.c`, `multiloaf.c`, `corediskout.c`), the
enfilade algorithms (`ndcuts.c`, `split.c`, `recombine.c`, `edit.c`,
`retrie.c`, `correspond.c`) and the daemon's single-threaded, blocking I/O
design (`bed.c`, `socketbe.c`), which needs restructuring rather than spot
fixes.

| Category | Count |
|---|---|
| Logic errors | 34 |
| Buffer overruns / out-of-bounds | 18 |
| Server robustness / security | 14 |
| Error handling / crash consistency | 13 |
| Use-after-free / leaks / stale data | 8 |
| Portability | 4 |
| NULL dereference | 1 |
| Undefined arithmetic | 1 |
| Informational (not bugs) | 2 |
| **Total** | **95** |

## Logic errors (34)

Wrong condition, sign, variable or list manipulation; results are wrong but memory is not directly corrupted.

- `src/bert.c:204` -- two bugs. (1) oldptr is reset only once, not per bucket, so a match at the head of bucket i is unlinked via a cell from an earlier bucket: the wrong list is spliced and the wrong cell freed (table corruption).
- `src/bert.c:215` -- removefromopen() deletes versions that are created && !modified; this deletes created && modified ones -- inverted, would discard edited versions once deleteversion() does anything.
- `src/context.c:100` -- if c's start equals nextc's start, whereoncontext(nextc) is ONMYLEFTBORDER, which fails "< ONMYLEFTBORDER"; on the next iteration clist==nextc also gives ONMYLEFTBORDER, failing "> ONMYLEFTBORDER", and so on, so c fal...
- `src/corediskout.c:330` -- packloaf() above already stored refcount 1, so this makes the new POOM orgl's refcount 2; the single deletefullcrumandgarbageddescendents() on replacement only drops it to 1, so old orgl loaves are never freed (disk s...
- `src/corediskout.c:390` -- this passes the height-0 placeholder tempcbc, not the orgl apex just read into crum2, so the orgl's subtree is never visited and its descendants' refcounts are never decremented (disk leak).
- `src/correspond.c:50` -- the inner loop advances the 'specset' parameter itself and never resets it, so after the first ispan specset is NULL and every later ispan in ispanset is silently ignored.
- `src/correspond.c:245` -- pairset is the HEAD of the chain built by makespanpairsforispan, so pointing at its ->nextspanpair means the next iteration (and the final "*pairsetptr = NULL") overwrites the head's link, discarding every pair after ...
- `src/correspond.c:275` -- the pair widths are not clipped to the remaining iwidth - sum, so the last pair can extend beyond the ispan's width (possible over-reporting).
- `src/credel.c:69` -- when grimreaper is NULL this grabs more core but still falls through to grimlyreap(), which (non-DISTRIBUTION build) calls gerror("nothing to reap!") and aborts.
- `src/credel.c:113` -- several problems with this block. (1) After the post-increment reaplevel is >= 2 whenever the outer test is true, so the "Recursive grimreaper call" message can never print.
- `src/credel.c:672` -- the size is rounded UP to whole HEADER units, so if incrementalallocsize (settable from the rc file) is not a multiple of sizeof(HEADER) the free list claims up to sizeof(HEADER)-1 bytes past the end of the malloc'd b...
- `src/disk.c:69` -- when THIS loaf's refcount drops to 0 the whole disk block is freed, even if other unterloafs packed in the same block are still live (numberofunterloafs > 0); the tombstone written by changeunterrefcount() is also nev...
- `src/disk.c:134` -- this repeats the test above, so it is dead code; the shrinking case (newlength < oldlength) never moves the following bytes, and humberput() below then writes a shorter refcount, leaving a stale byte that misaligns ev...
- `src/disk.c:144` -- sign inverted. When the refcount humber grows by (newlength - oldlength) bytes the loaf gets that much LARGER, so this should be size + newlength - oldlength.
- `src/disk.c:162` -- the byte count uses foo (offset of the byte AFTER the refcount field) instead of the offset of originalloafp, so it is short by roughly the header-field length minus 3; the last few bytes of the block are not shifted ...
- `src/disk.c:294` -- "end - &loaf" already includes the 6-byte block header, so subtracting SIZEOFUBERDISKHEADER again makes s six bytes smaller than the space that partialdiskalloc() / findandallocateinsidediskblocknumber() promised; a l...
- `src/disk.c:306` -- the unterloaf count is incremented even when an EXISTING unterloaf is being rewritten in place (the else-branch above, e.g. the granf/spanf tops rewritten at GRANFDISKLOCATION:0 on every diskflush via deletefullcruman...
- `src/diskalloc.c:87` -- the goodblock() check above aborts unless the block is ALREADY allocated, so this function can only ever clear a bit that is already clear (a no-op) -- it cannot mark a free block as used.
- `src/do1.c:118` -- broken (only used by commented-out debug code): each new node is never linked from the previous one, so the copy's ->next still points into the original list and the talloc'd nodes are orphaned. copyspanset() below li...
- `src/do2.c:21` -- ISPAN items from the caller's specset are linked into the result in place, so a following VSPEC's ispans are written into that item's ->next, mutating the caller's list (doshowrelationof2versions reuses version1/versi...
- `src/edit.c:139` -- wrong offset. Swapping [c0,c1) with [c2,c3), section 1 ([c0,c1)) should move to start c0+(c3-c2)+(c2-c1), i.e. diff c3-c1, but this computes c2-c0.
- `src/granf2.c:44` -- this reads the orglstuff arm of the granstuff union before infotype is checked.
- `src/multiloaf.c:119` -- off-by-one: the loop's "i++" runs after this, so the next block starts filling at index 1; slot 0 still holds the previous block's entry 0 and is written (and later read back) as a duplicate free-space entry.
- `src/ndcuts.c:79` -- the GRAN case is only half handled.  slicecbcpm treats the crum as 2D: it never splits the text in cinfo.textstuff, and its move2dinfo punning copies just sizeof(tumbler) bytes of the GRAN cinfo union via the type2dcb...
- `src/ndcuts.c:442` -- this sets the width in EVERY dimension to the cut offset measured in dimension 'index'.
- `src/orglinks.c:120` -- the V width is rebuilt from the I width via tumblerintdiff, which yields a single INT digit.
- `src/recombine.c:250` -- the nephew has already been adopted into me, so if makeroomonleftnd expands me leftward it adds 'base' to the nephew's cdsp as well -- and that cdsp is the very 'origin' being passed in -- so the dspsub below leaves t...
- `src/retrie.c:332` -- uses offsetptr (offset of the FIRST sibling) instead of localoffset (offset of this crum), so every bottom crum after the first in a sibling list gets the wrong totaloffset.
- `src/socketbe.c:199` -- moving the last player into slot i without updating fdtoplayer[players[i].socket] leaves that fd mapped to the old (now free) index.
- `src/spanf1.c:239` -- only the FIRST spec's docisa is used as homedoc for every result below, so a multi-document specset reports wrong docs; and if the first item is an ISPANID typespan, "docisa" is read from the span's stream field via t...
- `src/spanf2.c:33` -- the loop stops before testing the LAST element (it only compares nodes that have a successor), so a link equal to the tail -- including the only element of a one-item list -- is appended again as a duplicate.
- `src/split.c:36` -- for SPAN/POOM, splitcrum peels off only ONE son (peelcrumoffnd), yet the loop then moves on to the father.
- `src/sporgl.c:20` -- the caller's ISPANID item is spliced into the result list in place, so the next "*sporglsetptr = ..." (from a following VSPECID, or the final NULL) overwrites that item's ->next and corrupts/truncates the caller's spe...
- `src/tumbleari.c:109` -- the length-of-length thresholds disagree between the encoder and decoders: humberput() uses 1 byte for values < 128, intlengthoflength() switches to 2 bytes at 127, calculatetotallength() uses "< FIRSTCHAR - 1" while ...

## Buffer overruns / out-of-bounds (18)

Reads or writes outside an array or allocation.

- `src/bed.c:125` -- 1 << i is undefined for i >= 31 and fdtoplayer has only 32 entries; fds >= 32 (easily reached with 25 players plus log/disk files) index out of bounds.
- `src/bert.c:127` -- 'type' is the client-supplied OPEN type and is not range checked; values outside 0..2 index past bertTypeNames[] (wild read / crash).
- `src/bert.c:250` -- ret can be negative (exp is <= 0 and client-controlled via the FEBE tumbler prefix; large unsigned digit sums also convert to a negative int), and % of a negative int is negative, so berttable[] is indexed out of boun...
- `src/context.c:25` -- a 2D context is allocated with sizeof(type2dcontext), which is much smaller than typecontext (whose contextinfo union holds ~950 bytes of text), but it is returned and passed around as typecontext *.
- `src/context.c:330` -- vtlength < 0 means the crum and ispan do not overlap; taking its absolute value turns that into a bogus positive length.
- `src/corediskout.c:209` -- no bounds check while packing: nothing ensures the packed size fits in the buffer, or in one disk block (NUMBYTESINLOAF - SIZEOFUBERDISKHEADER = 1018).  typediskloaf is 1408 bytes, so loaves of 1019..1408 bytes pack "...
- `src/diskalloc.c:168` -- no range check: a negative block number (e.g. DISKPTRNULL, -1 -> mask[-1]) or one >= BITMAPSIZE*8 from a corrupt disk pointer reads outside bitmap[]/mask[] and may report a bogus block as allocated.
- `src/multiloaf.c:170` -- no range check on i.  diskntohs() sign-extends, so a free space that underflowed (loaf size > 1018, see partialdiskalloc()) gives a negative i, and any value > 1049 gives i >= NUMBEROFFREEDISKBUCKETS; either way fdord...
- `src/multiloaf.c:335` -- size is not checked against NUMBYTESINLOAF - SIZEOFUBERDISKHEADER (1018); the diagnostic above only prints.
- `src/multiloaf.c:462` -- wrong length: copying from lp + temp needs sizeof - (lp - loafp) - temp bytes; this reads temp - 1 bytes past the end of the 1024-byte block and shifts that garbage into it.
- `src/multiloaf.c:634` -- when ninsideloaf >= number this returns a pointer into the free space after the last loaf rather than NULL, so callers' NULL checks (readloaf) never fire and garbage is decoded as a loaf.
- `src/retrie.c:146` -- offset is a single tumbler but is passed as a typewid (two tumblers); makecontextfromcbc's movewisp() reads a whole typewid from it, overrunning this stack variable (found by AddressSanitizer on re-open).
- `src/socketbe.c:169` -- s is not checked against 32: fdtoplayer[s] overflows and 1 << s is undefined for s >= 31.
- `src/test.c:469` -- textstring is length-counted (textlength), not NUL-terminated; %s over-reads, past the array when full.
- `src/tumble.c:443` -- none of the branches below bound the exponent difference "temp" by NPLACES.
- `src/tumble.c:536` -- the bound test "i >= NPLACES" is inside the body, after mantissa[i] has already been read in the loop condition.
- `src/tumble.c:570` -- the "i >= NPLACES" check comes after the write and can only trigger once i == NPLACES has already been written.
- `src/tumble.c:605` -- only the upper bound is checked. A negative rightshift larger than idx makes idx + rightshift negative and the += below writes before the start of cptr->mantissa (corrupting exp/sign or memory).

## Server robustness / security (14)

Problems in the network-facing daemon: denial of service, unsafe signal handling, trusting client input.

- `src/bed.c:59` -- SIGPIPE -> crash() exits the whole daemon, so any one client disconnecting while the backend is writing to it kills every session without saving the enfilades.
- `src/bed.c:112` -- readiness is tested on the raw fd, but requests are read through stdio (player[].inp).
- `src/bed.c:137` -- xanadu() reads the whole request with blocking stdio; a client that sends a partial request (or stalls mid-insert) hangs the server for all users.
- `src/bed.c:187` -- this handler calls stdio, writeenfilades() and exit(), none of which are async-signal-safe; it can corrupt state if the signal arrives in the middle of a request or a malloc.
- `src/bed.c:208` -- no EOF check -- a client that connects and closes before sending a newline makes this loop spin forever (getc keeps returning EOF), hanging the whole daemon and flooding backenderror with '.'.
- `src/bed.c:232` -- frontendeof is only valid while xanadu() is active, but pullc()/xuputc() also run from new_players() (getrequest/getxaccount on a fresh connection).
- `src/bert.c:326` -- 'mode' is an unvalidated client value; gerror() abort()s, so one bad OPEN request kills the multi-user daemon for everyone without saving state.
- `src/do2.c:32` -- a client-supplied zero docisa reaches qerror(), which abort()s -- one bad request kills the multi-user daemon.
- `src/get2fe.c:46` -- -- stripping bit 7 silently corrupts any 8-bit/UTF-8 text a client inserts (presumably a 7-bit-era choice).
- `src/socketbe.c:105` -- blocking read from an unauthenticated new connection inside the single-threaded server; a client that connects and sends nothing hangs every other user.
- `src/socketbe.c:115` -- getrequest()'s result is ignored (the request need not be XACCOUNT).
- `src/socketbe.c:141` -- devicename comes straight from the remote client and is passed to fopen() for read and write: any network client can make the server open (and with "w", truncate) an arbitrary file the daemon can access.
- `src/socketbe.c:250` -- fprintf, close and exit are not async-signal-safe; this handler should only use _exit() and write().
- `src/xumain.c:108` -- 'file' is never initialized (the sprintf that named it was commented out), so garbage is appended to the shell command, then fopen()ed and unlink()ed below.

## Error handling / crash consistency (13)

Ignored failures, short reads/writes, and disk updates that a crash can leave inconsistent.

- `src/disk.c:192` -- findinsideloaf() never returns NULL (it returns a pointer past the last loaf), so the fallback above is dead and a bad insidediskblocknumber silently reads free space as a loaf.
- `src/disk.c:240` -- a short read (e.g. file truncated by a crash) is treated as success, leaving the tail of *loafptr uninitialized; it is then cached in the hash and may be written back to disk.
- `src/disk.c:348` -- a short write is treated as success, and the hash cache was already updated above, so the in-memory and on-disk copies can silently diverge.
- `src/disk.c:381` -- when an existing file is opened the header is not rewritten, so hasenftops stays TRUE on disk for the whole session while blocks (granf/spanf tops, refcounts, partial blocks) are modified in place.
- `src/diskalloc.c:101` -- a short read of the ~50 KB header is accepted; the rest of diskheader keeps whatever was there before.
- `src/diskalloc.c:111` -- an existing file whose header says !hasenftops (e.g. after a crash before diskallocexit(), or a short read) is silently re-initialized; initenffile() then overwrites its header, discarding all data in enf.enf without ...
- `src/diskalloc.c:148` -- only -1 is treated as failure; a short write of this ~50 KB header is accepted.
- `src/do1.c:271` -- docopyinternal()'s result is ignored, so a failed copy still reports a successful (empty) new version.
- `src/genf.c:201` -- abort: reserve() calls gerror() if the crum is already RESERVED, yet the "oldage != RESERVED" test below shows that case was expected.
- `src/get1fe.c:249` -- parse failures are ignored, and a valid open with type NOBERTREQUIRED is reported as a failure, so doopen()'s NOBERTREQUIRED case is unreachable from the FEBE front end.  type and mode are otherwise unvalidated client...
- `src/get2.c:134` -- when inp already is stdin, EOF is never resolved: the caller loops forever and xumain spins printing "endfile"/prompts instead of exiting at end of input.
- `src/put.c:118` -- write() to the fd bypasses the stdio buffer that all other output uses, so text can appear before earlier, still-buffered fprintf output (always when outp is a pipe/file).
- `src/retrie.c:243` -- any non-NULL infoptr aborts the server here (both build modes), yet retrieverestricted() turns any non-NULL docisaptr into one.

## Use-after-free / leaks / stale data (8)

Lifetime errors: freed or dangling memory, resource leaks, stale caches.

- `src/alloc.c:177` -- validallocthinge() is a stub that always returns 1, so this check never fires.
- `src/cashedisk.c:36` -- a cache hit bypasses the goodblock() check done in actuallyreadrawloaf(), and diskfree() never invalidates the cache, so a freed block's stale contents are returned instead of an error.
- `src/corediskout.c:59` -- granf/spanf->leftbroorfather are left pointing at this stack object after return (dangling if they outlive the call).
- `src/edit.c:21` -- passes the ADDRESS of the context's corecrum field (a pointer inside the typecrumcontext), not the crum itself, so freecrum operates on the context struct.
- `src/multiloaf.c:227` -- the hash-table cell unlinked here is never freed (only the ordered-table cell is freed below): one cell leaks per partial allocation in a long-running backend.
- `src/recombine.c:192` -- use-after-free / double free: takenephewnd() itself frees bro (disown + freecrum) once its last son is taken, after which this reads bro->numberofsons and then disowns and frees bro a second time.
- `src/socketbe.c:94` -- every 'break' error path below leaks the accepted socket and any FILEs already fdopen'd for it.
- `src/socketbe.c:191` -- only the fd is closed; the two FILEs from fdopen() (or fopen() for the devicename case, whose output fd is never closed at all) are never fclose'd, leaking memory and fds on every disconnect.

## Portability (4)

Code that depends on word size, ABI or platform details.

- `src/bed.c:106` -- INT used as an fd_set bitmask; see socketbe.c.
- `src/socketbe.c:66` -- the fd set is kept as a bitmask in an integer and passed to select() as an fd_set *.
- `src/test.c:977` -- with DISTRIBUTION defined this function (and likewise checkwholesubtree, checkenftypes, checkthebleedingcrum) falls off the end without a return value; using the result is undefined behavior.
- `src/tumbleari.c:141` -- with XU_WORD_BITS=64 these (int) casts truncate i, so values >= 2^31 can be rejected as negative and values >= 2^32 can pass (e.g. 2^32+5 -> 5); the 5-byte encoding below then silently stores only the low 32 bits.

## NULL dereference (1)

- `src/ndcuts.c:251` -- 'bro' is never advanced: the loop steps 'ptr' instead, so if the first brother has no room the test keeps examining the same bro while ptr walks off the end and findrightbro(NULL) dereferences NULL.

## Undefined arithmetic (1)

Signed overflow or invalid shifts.

- `src/tumble.c:80` -- unsigned tdigits are compared by signed subtraction through INT*.

## Informational (not bugs) (2)

Notes recording a porting decision.

- `src/disk.c:340` -- this was fseek(enffiledes, ...), but enffiledes is a Unix file descriptor, not a FILE * -- with implicit declarations that passed an int as a FILE * (a crash).
- `src/get1fe.c:155` -- was "return (getnumber(...))" from a function used as a void request handler; the result is now discarded.

