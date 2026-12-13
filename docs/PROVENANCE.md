# Clean-room rules

This project builds open-source, AIX-compatible tooling. IBM AIX installation
media is used only as private reference material.

## Two zones

| Zone | Location | Contents | In git? |
|---|---|---|---|
| Private reference | `private/` | Anything extracted from IBM media: headers, libraries, kernel, export lists derived from them | **Never** |
| Open repo | everything else | Original code, plus interface *facts* with a recorded source | Yes |

## What may cross from private to open

- Interface facts: symbol names, constant values, struct sizes/offsets,
  calling-convention details. Record each with its source (below).
- Pass/fail results of tests run against the private reference.

## What may not cross

- Header text, comments, or code copied from IBM files, even reformatted.
- IBM binaries or byte ranges from them.

## Preferred sources, in order

1. IBM public documentation (Technical Reference, Files Reference, XCOFF spec).
2. Permissively licensed open-source projects that already encode AIX facts
   (Go `golang.org/x/sys/unix` BSD-3, Rust `libc` MIT/Apache-2.0).
3. The private reference, to check or fill gaps from 1 and 2.

Each fact file in the open repo names which of these it came from.

The review record — per-file source attribution and the review log — lives in
[`PROVENANCE-REVIEW.md`](PROVENANCE-REVIEW.md).
