#pragma once

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <iosfwd>
#include <string>
#include <vector>

#include <wolf-midi/MidiFile.h>

namespace MidiTest
{
    using Bytes = std::vector<unsigned char>;

    struct Counters {
        int checks = 0;
        int failures = 0;
    };

    void check(Counters &counters, bool condition, const std::string &what);
    void checkEqual(Counters &counters, long long actual, long long expected, const std::string &what);

    std::vector<char> chars(const std::string &text);
    std::vector<char> chars(std::initializer_list<int> values);
    Bytes bytes(std::initializer_list<int> values);
    Bytes readFile(const std::filesystem::path &path);

    void append(Bytes &target, std::initializer_list<int> values);
    void appendBytes(Bytes &target, const Bytes &values);
    void appendU16(Bytes &target, uint16_t value);
    void appendU32(Bytes &target, uint32_t value);
    void appendVLQ(Bytes &target, uint32_t value);
    void appendText(Bytes &target, const std::string &text);

    Bytes header(int format, int trackCount, int division);
    Bytes trackChunk(const Bytes &body);
    Bytes smf(int format, int division, const std::vector<Bytes> &trackBodies);
    Bytes endOfTrack();

    std::filesystem::path dataDirectory();

    struct LoadOutcome {
        bool loaded = false;
        bool threw = false;
        std::string error;
    };

    LoadOutcome loadBytes(Midi::MidiFile &file, const Bytes &data);
    LoadOutcome loadStream(Midi::MidiFile &file, const std::string &data);

    struct SaveOutcome {
        bool saved = false;
        bool threw = false;
        std::string bytes;
        std::string error;
    };

    SaveOutcome saveStream(Midi::MidiFile &file);

    struct EventSnapshot {
        int type = 0;
        int32_t tick = 0;
        int track = 0;
        int voice = 0;
        int note = 0;
        int velocity = 0;
        int amount = 0;
        int number = 0;
        int value = 0;
        int numerator = 0;
        int denominator = 0;
        std::vector<char> data;

        bool operator==(const EventSnapshot &other) const;
        bool operator!=(const EventSnapshot &other) const { return !(*this == other); }
    };

    std::vector<EventSnapshot> snapshot(const Midi::MidiFile &file);
    std::string describeDifference(const std::vector<EventSnapshot> &expected,
                                   const std::vector<EventSnapshot> &actual);

    struct EventCounts {
        long long notesOn = 0;
        long long notesOff = 0;
        long long keyPressure = 0;
        long long channelPressure = 0;
        long long controlChanges = 0;
        long long programChanges = 0;
        long long pitchWheels = 0;
        long long sysex = 0;
        long long meta = 0;
        long long tempo = 0;
        long long timeSignatures = 0;
        long long trackNames = 0;
        long long lyrics = 0;
        long long markers = 0;
        long long maxTick = 0;
    };

    EventCounts countEvents(const Midi::MidiFile &file);
} // namespace MidiTest
