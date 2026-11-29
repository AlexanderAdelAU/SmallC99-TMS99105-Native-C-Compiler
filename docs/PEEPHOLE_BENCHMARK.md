# Native peephole benchmark (Stage 1)

## Hardware baseline (reported 2026-11-29)

The same BYTE Sieve of Eratosthenes source (`SIEVE.C`, 10 iterations,
`SIZE=8190`) is compiled by both compilers and run on the TMS99105 SBC.

| Compiler | SBC elapsed time |
| --- | ---: |
| smallcp.exe | 8.7 s |
| SMALLC99 (before optimisation) | 13.7 s |
| SMALLC99 (Stage 1 indexed-load branch) | 12.1 s |

SMALLC99 takes 5.0 s longer (approximately 57.5% longer elapsed time).
The goal is to close this runtime gap without changing program output.

The Stage 1 binary linked to 21,380 bytes (0x5384), and the SBC reported
the expected `1899 primes.` The original pre-optimisation binary size
was not retained, so 21,380 bytes is the size baseline for subsequent
experiments. The elapsed-time saving was 1.6 seconds (11.7%).

## Stage 1 experiment

The first native peephole rule replaces a staged `POINT1s, MOVE21,
GETw1p(0)` local-word load with indexed `MOV @offset(FP),R4` **only**
when a conservative lookahead proves the old R3 address is dead.
The original assembly sequence remains the fallback.

Validation before merge:

1. Build the native compiler and check overlay/linker size limits.
2. Compile the existing 24-program regression set and inspect intended
   assembly changes; update golden assembly only after validating them.
3. Run LANGTEST, STRUCTTEST, PTRTEST and ARRTEST on the emulator/SBC.
4. Compile this *same* SIEVE source with both compilers; confirm 10
   iterations and 1899 primes and measure code size and SBC elapsed time.
5. Repeat SBC timings several times with the same timer and setup.

No post-change timing is recorded until it has been measured on the SBC.

## Stage 2 candidate (not yet measured)

Add a narrowly matched indexed word store for `POINT1s, MOVE21,
GETw1n, PUTwp1`, provided the address left in R3 is dead afterward.
Record the next SBC timing and linked image size before widening the rule.
