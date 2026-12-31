# Test-data generators

Python 3 scripts that write four of the engine-test data files from a
model of the edits (where each character of the text ends up), so that
the expected FEBE replies are computed rather than copied from the
engine:

| Script | Writes | Cases from | Header |
|---|---|---|---|
| `gen_engine_edit.py [STAGE]` | `tests/unit/data/engine-edit.txt` | `edit_cases.py` (+ `edit_extra.txt`, hand-written scenarios kept verbatim) | `edit_header.txt` |
| `gen_engine_disk.py` | `tests/unit/data/engine-disk.txt` | `disk_cases.py` (its last scenario is hand-written) | `disk_header.txt` |
| `gen_engine_crash.py` | `tests/unit/data/engine-crash.txt` | `crash_cases.py` (`NMAX` in the environment: crash points per request, default 6; `NMAXSMALL` for the scenarios with a tiny space map, default 13) | `crash_header.txt` |
| `gen_engine_versions.py` | `tests/unit/data/engine-versions.txt` | the script itself (hand-designed scenarios and random ones with fixed seeds) | in the script |

`model.py` holds what they share: the test text (the first paragraph of
`docs/tumblers.md` section 3), escaping for the data files, and a model
of REARRANGE.  `gen_engine_versions.py` has a model of its own: every
document's text as atoms with their I-addresses, from which it checks
the text after each INSERT, DELETEVSPAN, REARRANGE, COPY and
CREATENEWVERSION, `retrieve()` of the POOM (positions to I-addresses and
back), and SHOWRELATIONOF2VERSIONS (of whole documents, and of specsets
of several documents and V-spans); documents with links have their text
edited and the links' V-positions (2.x) checked (RETRIEVEV of the link subspace,
RETRIEVEDOCVSPAN).  Each script writes the file in place, or to the `.txt`
path given as its last argument.  Run from anywhere:

    python3 tools/testgen/gen_engine_crash.py
    tools/testgen/dropxpass.sh tests/unit/data/engine-crash.txt

The generated files are committed and must stay identical to the
scripts' output: add a scenario to the cases file (or, for one the model
cannot express, to the hand-written part) and regenerate, rather than
editing the data file.  Cases the model marks `xfail` (a known bug) that
pass are found by `dropxpass.sh DATAFILE [BUILD_DIR]`, which removes their
prefix.
