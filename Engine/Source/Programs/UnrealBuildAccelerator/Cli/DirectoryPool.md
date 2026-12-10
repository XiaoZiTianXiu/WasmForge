# UbaCli directory pools

Use `-dirpool=<pooldir>` instead of `-dir=<rootdir>` when several UbaCli
processes on the same machine need separate storage directories:

```text
UbaCli -dirpool=D:\UbaPool local <command>
UbaCli -dirpool=/var/tmp/uba-pool local <command>
```

Options go before `local`, `native`, `remote`, etc., as with `-dir`.
Supplying both `-dir` and `-dirpool` is an error.

UbaCli exclusively claims the lowest available numbered slot, starting at
`0`. It creates the pool and slot as needed and grows without a configured
limit when existing slots are busy. A released slot retains its CAS and
session data for reuse. The selected path is printed at startup.

The pool contains data directories `0/`, `1/`, etc., and persistent lock files
`0.lock`, `1.lock`, etc. Lock files are outside the data directories so utility
commands such as `-delete` cannot remove a live claim. Their presence does
**not** mean a slot is busy: Windows exclusive file handles or POSIX `flock`
provide the actual claim. Handles are non-inheritable/close-on-exec and held
until storage and session teardown completes; the OS also releases them when
UbaCli crashes or is killed.

Use a local filesystem, not a network share. All users of these data directories
must use `-dirpool`: a separate process using `-dir=<pooldir>/0` does not
participate in pool locking. Do not remove lock files or the pool root while
any pool users are running. Stop them first when manually cleaning the pool.

This option only coordinates storage directories, not listening ports or
explicitly configured log/trace output paths.

## Regression tests

```text
python Cli/Tests/DirectoryPoolRegression.py <path-to-built-UbaCli>
```

The same test runs on Windows and Linux, using temporary pools and native
Python children. It covers simultaneous startup, growth, first-free reuse,
retained contents, forced termination, empty-slot deletion and reuse, and
argument/filesystem errors.
