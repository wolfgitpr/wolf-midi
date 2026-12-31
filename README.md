# wolf-midi

wolf-midi is a small C++17 library for reading, editing and writing Standard MIDI Files (SMF). It provides an in-memory event model, SMF format 0, 1 and 2 file I/O, and tick/time conversion for PPQ and SMPTE timing. The project descends from [QMidi](https://github.com/waddlesplash/QMidi).

## Install

The package is available from vcpkg:

```bash
vcpkg install wolf-midi
```

```cmake
find_package(wolf-midi)
target_link_libraries(${PROJECT_NAME} PRIVATE wolf-midi::wolf-midi)
```

## Build

The library requires a C++17 compiler.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

| CMake option | Default | Effect |
| --- | --- | --- |
| `WOLF_MIDI_BUILD_STATIC` | `OFF` | Build a static library instead of a shared library. |
| `WOLF_MIDI_BUILD_TESTS` | `OFF` | Build the test executable and register it with CTest. |
| `WOLF_MIDI_INSTALL` | `ON` | Generate install and CMake package rules. |

## Tests

Tests are not built by default. Enable them explicitly and run them through CTest:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DWOLF_MIDI_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The test executable combines the original round-trip checks, protocol and API boundary tests, and a corpus suite backed by 19 unmodified Public Domain or CC0 MIDI files from the vendored `public-domain-midi` collection. The tests are offline and deterministic. See [the corpus notes](tests/data/public-domain-midi/README.md) for provenance and coverage.

The GitHub Actions workflow builds and tests shared and static configurations with MSVC on Windows, GCC and Clang on Linux, and AppleClang on macOS. Every job installs the library, then builds and runs the consumer project in `tests/package` against the installed CMake package. An additional Linux job runs the tests under AddressSanitizer and UndefinedBehaviorSanitizer with strict compiler warnings.

## Quick start

```c++
#include <wolf-midi/MidiFile.h>
#include <iostream>

int main() {
    Midi::MidiFile midi;
    if (!midi.load("input.mid")) {
        std::cerr << "Failed to load input.mid\n";
        return 1;
    }

    const auto events = midi.events();
    std::cout << events.size() << " events in format " << midi.fileFormat() << '\n';

    if (!midi.save("output.mid")) {
        std::cerr << "Failed to save output.mid\n";
        return 1;
    }
    return 0;
}
```

A file can also be built from scratch:

```c++
Midi::MidiFile midi;
midi.setFileFormat(0);
midi.setResolution(480);
const int track = midi.createTrack();
if (midi.createNote(track, 0, 480, 0, 60, 100, 64) == nullptr || !midi.save("example.mid")) {
    return 1;
}
```

## File support

- Reading accepts SMF format 0, 1 and 2, PPQ timing, and the SMPTE 24, 25, 29.97-drop and 30 frame rates. Malformed headers, invalid chunk bounds, invalid event encodings and truncated required data are rejected. Unknown non-track chunks before the declared tracks, bytes after the declared final track, and RIFF padding after the SMF payload are ignored.
- Writing accepts format 0, 1 and 2 with at least one track. Format 0 must contain exactly one track. PPQ resolution must be in `1..32767`; SMPTE resolution must be in `1..255`.
- Channel voice messages include NoteOff, NoteOn, KeyPressure, ChannelPressure, ControlChange, ProgramChange and PitchWheel. Running status is decoded on load. A NoteOn with velocity zero is stored as a NoteOff with the default stop velocity `64`.
- Meta events and SysEx events are stored with raw payload bytes. Unknown meta types and SysEx escape messages survive a load and save round trip. End-of-Track meta events are not stored in the event list. Each track retains its own ending tick, and the writer emits End-of-Track automatically.

## Error handling

- `load` returns `false` for input that fails validation, including unsupported headers, invalid chunk or event structures, truncated required data, I/O failures and stream errors, instead of throwing, and leaves the object empty. Exceptions thrown while reading or parsing are caught. The full input stream is buffered in memory before parsing.
- `save` returns `false` when the file model cannot be encoded or the output fails, without throwing. Serialization validates the complete file before writing output.
- Path-based `save` writes a sibling temporary file and replaces the destination only after the complete file has been written and flushed. A failed serialization or write leaves an existing destination untouched and removes the temporary file.
- `save(std::ostream &)` validates the model before writing, but a failing stream can still leave a partial prefix in that stream. Callers should treat any `false` return as an incomplete write.

## Events and ownership

`Midi::MidiFile` owns every `MidiEvent` pointer in its event list. Copying a file is disabled. Moving a file transfers its events, tracks, tempo index and requested ending ticks and leaves the source empty and reusable.

- `events()` returns a copy of the pointer list. `eventsForTrack(track)` and `events(voice)` return borrowed pointers selected from that list. Meta and SysEx events default to voice `-1`, so `events(-1)` includes them.
- `addEvent(tick, event)` inserts an event and takes ownership of it. It ignores `nullptr` and pointers already owned by this file, which remain owned by this file. The caller must not pass a pointer still owned by another file or already deleted.
- `removeEvent(event)` detaches an event without deleting it and leaves ownership with the caller. `removeTrack(track)` removes the track identifier, deletes all events assigned to that track and clears its requested ending tick.
- Events are kept in tick order, with insertion order preserved for equal ticks. Call `sort()` after changing a tick or after changing the type, number or track of a tempo meta event. `sort()` is stable and rebuilds the track-0 tempo index from the current event fields.
- `oneTrackPerVoice()` converts a format 0 file to a new format 1 file and returns `nullptr` for other formats. Track 0 receives all meta events except TrackName, which is assigned to track 1. Other events are grouped by their voice value onto tracks allocated as needed, starting from the next available track identifier. If the source has a requested ending tick, every output track receives the source's effective ending tick. Without one, each output track keeps the default of ending at its own last event.

## Track ending ticks

End-of-Track events are generated by the writer rather than stored as `MidiEvent` objects. Each track separately retains an optional requested ending tick. New tracks have no requested ending tick, so they end at their last event, or at tick 0 when empty.

`trackEndTick(track)` returns the effective ending tick: the later of the track's last event tick and its requested ending tick. `setTrackEndTick(track, tick)` stores a non-negative requested ending tick for an existing track and returns `true`. It returns `false` without changing the file when the track is unknown or the tick is negative. A requested tick below the last event is treated as a lower bound. Removing events keeps the requested ending tick, while adding or moving events past it advances the effective end.

Loading records the file's End-of-Track tick for every track as its requested ending tick. Saving writes End-of-Track at the effective ending tick. It returns `false` when the final delta exceeds the SMF 28-bit VLQ limit. Requested ending ticks follow moves and are cleared by `clear()` and `removeTrack()`.

## Event construction and validation

All event factories return `nullptr` without changing the file when the track identifier does not exist, the tick is negative, or a field or payload cannot be represented in SMF.

| Factory family | Accepted values |
| --- | --- |
| Channel voice factories | `voice` in `0..15`; `note`, `velocity`, `amount`, `number` and controller `value` in `0..127`; PitchWheel `value` in `0..16383`. |
| `createNote` | Both ticks must be non-negative and `end_tick >= start_tick`. It returns the NoteOn event; a same-tick note keeps NoteOn before NoteOff. |
| `createTempoEvent` | Finite BPM where the unrounded quotient `60000000 / BPM` is in the closed range `1..16777215`; the stored 24-bit microseconds-per-quarter value is rounded. |
| `createTimeSignatureEvent` | Numerator in `1..255`; denominator is a positive power of two that fits in `int`. |
| `createSysexEvent` | Non-empty data whose first byte is `0xF0` or `0xF7`, with at most `0x0FFFFFFF` following bytes. |
| `createMetaEvent` | Meta type in `0..127`, excluding `0x2F` (End of Track), with at most `0x0FFFFFFF` payload bytes. Payload bytes are stored verbatim and are not validated for a particular meta type. |
| `createVoiceEvent` | One valid channel voice message with status in `0x80..0xEF` and 7-bit data bytes. |

Use `createTempoEvent` and `createTimeSignatureEvent` when constructing known meta events with validated payloads. Generic meta events preserve their bytes unchanged.

`MidiEvent::setMessage(uint32_t)` decodes one packed channel voice message and clears fields left over from a previous message shape. Status bytes are `0x80..0xEF`, and every used data byte must be in `0x00..0x7F`. An invalid status or data byte resets the event to `Invalid`, clears all message fields and payload data, and preserves tick and track. `message()` packs the channel voice fields in host memory order with the status byte in the lowest byte and returns `0` for non-channel events. Fields changed directly through setters are not validated before packing.

For TimeSignature meta events, `numerator()` and `denominator()` expose cached values from payload bytes 0 and 1 when created or loaded and representable as `int`. `data()` is authoritative: `setNumerator`, `setDenominator` and `setData` do not synchronize the cached fields.

## Timing conversion

`timeFromTick`, `tickFromTime`, `beatFromTick` and `tickFromBeat` support PPQ and the SMPTE frame rates listed above. They return `-1` or `-1.0f` for a zero or negative resolution or an unknown division type, but do not enforce the writer's upper bounds on resolution. Conversions from a time or beat also reject non-finite inputs and results outside the 32-bit tick range.

PPQ conversion starts at 120 BPM and applies tempo meta events found on track 0. The API has no track parameter for tempo lookup, so format 2 files use only the track-0 tempo map for global time conversion. Tempo events outside track 0 or with invalid payloads do not affect conversion.

## License

The project is distributed under the terms in [LICENSE](LICENSE). Vendored corpus notices and per-file provenance are under [tests/data/public-domain-midi](tests/data/public-domain-midi).
