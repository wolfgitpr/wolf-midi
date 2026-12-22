# Public-domain MIDI corpus

This directory vendors 19 unmodified Standard MIDI Files from
[`@tactilegalactic/public-domain-midi`](https://github.com/tactilegalactic/public-domain-midi),
version `1.0.0`, tag `v1.0.0`, commit `09b39605e6654f3e71756ce19c1b505d63f90054`.

## Provenance and rights

The upstream collection publishes 1,014 MIDI editions with an explicit
per-file Public Domain or CC0-1.0 provenance record. Its sources include the
Mutopia Project, PDMX/MuseScore contributors, IMSLP, Wikimedia Commons and
other public-domain archives.

No blanket license is inferred for the collection. Each selected file keeps
its source URL, revision, contributor, license and SHA-256 in
[`provenance.json`](provenance.json). The upstream `LICENSE`, `NOTICE` and
`PROVENANCE.md` are preserved unchanged as
[`UPSTREAM_LICENSE.txt`](UPSTREAM_LICENSE.txt),
[`UPSTREAM_NOTICE.txt`](UPSTREAM_NOTICE.txt) and
[`UPSTREAM_PROVENANCE.md`](UPSTREAM_PROVENANCE.md).

The upstream provenance files reference `catalog.json`, `evidence/` and
`research.md`, which are not vendored here. The records are published upstream
declarations, not an independent legal audit; `provenance.json`,
`manifest.tsv` and the 19 MIDI files are the local corpus records.

## Coverage

| Fixture | Format / PPQ / tracks | Coverage focus |
| --- | --- | --- |
| `mary-lamb-bandgeek.mid` | 1 / 480 / 1 | Tiny single-track file with running status |
| `happy-birthday-acheson.mid` | 1 / 480 / 2 | Two time signatures and two tracks |
| `kocka-leze-dirou.mid` | 1 / 384 / 2 | PPQ 384 without running status |
| `alle-meine-entchen.mid` | 1 / 480 / 2 | Control changes and PitchWheel values |
| `tinsagu-nu-hana.mid` | 0 / 960 / 1 | Format 0, PPQ 960, dense PitchWheel stream |
| `entertainer-live.mid` | 0 / 96 / 1 | Format 0, PPQ 96, 2,655 notes, running status |
| `bertini-etude-32-10.mid` | 0 / 480 / 1 | Format 0 with SMPTE offset meta `0x54` |
| `praeger-adagio-religioso.mid` | 1 / 480 / 2 | 21 tempo events and 12 time signatures |
| `praeger-capriccio-a.mid` | 1 / 480 / 2 | 270 tempo events across a wide tempo range |
| `la-caroline.mid` | 1 / 256 / 2 | PPQ 256 and repeated tempo changes |
| `dittrich-sakura.mid` | 1 / 1024 / 2 | PPQ 1024, 126 tempo events, unbalanced note pairing |
| `byrd-battell.mid` | 1 / 96 / 8 | PPQ 96 polyphony, 18 time-signature events, sequencer-specific meta |
| `czerny-robert-diable-332.mid` | 1 / 120 / 5 | PPQ 120, 26,406 events, no time-signature events |
| `marseillaise.mid` | 1 / 384 / 5 | Program Name meta `0x08`, Device Name meta `0x09`, zero-numerator time signature |
| `mutopia-459-1.mid` | 1 / 384 / 21 | Large vocal score with 2,842 lyric events |
| `rathgeber-14-18.mid` | 1 / 384 / 13 | 4,814 PitchWheel events and 1,903 lyric events |
| `turner-morceaux-salon.mid` | 1 / 480 / 2 | 191 tempo events with repeated tempo changes |
| `el-salvador-anthem.mid` | 1 / 480 / 12 | Non-standard SMPTE-offset frame-rate code in a valid track stream |
| `openscore-4836123.mid` | 1 / 480 / 53 | 53 tracks, 41,338 events, 23,407 control changes, running status |

The subset exercises PPQ resolutions 96, 120, 256, 384, 480, 960 and 1024,
format 0 and format 1 files, one to 53 tracks, single- and multi-byte VLQ
delta times, running status across delta times, tempo maps from one to 270
events, varied time signatures, 14-bit PitchWheel values, lyrics, device and
program names, sequencer-specific meta events, and files with more NoteOn or
NoteOff events than their counterparts.

## Expected values

[`manifest.tsv`](manifest.tsv) is the single source of expected header fields
and event counts. Its values were computed independently from a raw SMF scan,
not with wolf-midi, and were cross-checked with
[mido](https://github.com/mido/mido) for the 18 files it accepts.

mido rejects `el-salvador-anthem.mid` because its SMPTE offset uses a
non-standard frame-rate code. A raw scan confirms that its remaining bytes
form a normal 12-track format 1 file, so the raw scan is authoritative for
that fixture.

The test suite runs offline against these 19 vendored files.
