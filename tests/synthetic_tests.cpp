#include "test_suites.h"
#include "test_support.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace
{
    using MidiTest::Bytes;
    using MidiTest::Counters;

    uint32_t packMessage(const unsigned char b0, const unsigned char b1 = 0, const unsigned char b2 = 0,
                         const unsigned char b3 = 0) {
        unsigned char bytes[4] = {b0, b1, b2, b3};
        uint32_t value = 0;
        std::memcpy(&value, bytes, sizeof(value));
        return value;
    }

    bool near(const double actual, const double expected, const double tolerance = 0.0001) {
        return std::fabs(actual - expected) <= tolerance;
    }

    void checkSnapshot(Counters &counters, const Midi::MidiFile &file,
                       const std::vector<MidiTest::EventSnapshot> &expected, const std::string &what) {
        const auto actual = MidiTest::snapshot(file);
        const bool equal = actual == expected;
        MidiTest::check(counters, equal,
                        what + (equal ? std::string() : " (" + MidiTest::describeDifference(expected, actual) + ")"));
    }

    MidiTest::EventSnapshot makeSnapshot(const Midi::MidiEvent::EventType type, const int tick, const int track,
                                         const int voice = -1, const int note = -1, const int velocity = -1,
                                         const int amount = -1, const int number = -1, const int value = -1,
                                         const std::vector<char> &data = {}) {
        MidiTest::EventSnapshot snapshot;
        snapshot.type = static_cast<int>(type);
        snapshot.tick = tick;
        snapshot.track = track;
        snapshot.voice = voice;
        snapshot.note = note;
        snapshot.velocity = velocity;
        snapshot.amount = amount;
        snapshot.number = number;
        snapshot.value = value;
        snapshot.numerator = -1;
        snapshot.denominator = -1;
        snapshot.data = data;
        return snapshot;
    }

    bool hasMetaEvent(const Midi::MidiFile &file, const int number, const std::vector<char> &data) {
        const auto events = file.events();
        for (const auto *event : events) {
            if (event->type() == Midi::MidiEvent::Meta && event->number() == number && event->data() == data) {
                return true;
            }
        }
        return false;
    }

    class ShortWriteBuffer final : public std::stringbuf {
    public:
        explicit ShortWriteBuffer(const std::size_t byteLimit) : limit(byteLimit) {}

        std::streamsize xsputn(const char *data, const std::streamsize count) override {
            if (written >= limit) {
                return 0;
            }
            const auto remaining = static_cast<std::streamsize>(limit - written);
            const auto accepted = std::min(count, remaining);
            const auto stored = std::stringbuf::xsputn(data, accepted);
            written += static_cast<std::size_t>(stored);
            return stored;
        }

    private:
        std::size_t limit;
        std::size_t written = 0;
    };

    void testMessagePacking(Counters &counters) {
        std::cout << "=== Event message packing ===" << std::endl;
        struct Case {
            const char *name;
            Midi::MidiEvent::EventType type;
            int voice;
            int note;
            int velocity;
            int amount;
            int number;
            int value;
            unsigned char status;
            unsigned char b1;
            unsigned char b2;
            bool hasSecondData;
        };
        const Case cases[] = {
            {"NoteOff", Midi::MidiEvent::NoteOff, 5, 60, 33, -1, -1, -1, 0x85, 60, 33, true},
            {"NoteOn", Midi::MidiEvent::NoteOn, 15, 127, 1, -1, -1, -1, 0x9F, 127, 1, true},
            {"KeyPressure", Midi::MidiEvent::KeyPressure, 2, 64, -1, 99, -1, -1, 0xA2, 64, 99, true},
            {"ControlChange", Midi::MidiEvent::ControlChange, 3, -1, -1, -1, 7, 127, 0xB3, 7, 127, true},
            {"ProgramChange", Midi::MidiEvent::ProgramChange, 4, -1, -1, -1, 120, -1, 0xC4, 120, 0, false},
            {"ChannelPressure", Midi::MidiEvent::ChannelPressure, 6, -1, -1, 77, -1, -1, 0xD6, 77, 0, false},
        };
        for (const auto &item : cases) {
            Midi::MidiEvent event;
            const uint32_t packed = packMessage(item.status, item.b1, item.b2);
            event.setMessage(packed);
            const bool fields = event.type() == item.type && event.voice() == item.voice && event.note() == item.note &&
                event.velocity() == item.velocity && event.amount() == item.amount && event.number() == item.number &&
                (item.value < 0 || event.value() == item.value);
            MidiTest::check(counters, fields,
                            std::string(item.name) + ": setMessage decodes the channel message fields");
            MidiTest::check(counters, event.message() == packed,
                            std::string(item.name) + ": message repacks identical bytes");
            Midi::MidiEvent copy;
            copy.setMessage(event.message());
            MidiTest::check(counters,
                            copy.type() == event.type() && copy.voice() == event.voice() &&
                                copy.note() == event.note() && copy.velocity() == event.velocity() &&
                                copy.amount() == event.amount() && copy.number() == event.number() &&
                                copy.value() == event.value(),
                            std::string(item.name) + ": message round trip preserves decoded fields");
        }

        const int pitchValues[] = {0, 1, 127, 128, 255, 4096, 8191, 8192, 16383};
        for (const int value : pitchValues) {
            const unsigned char lsb = static_cast<unsigned char>(value & 0x7F);
            const unsigned char msb = static_cast<unsigned char>((value >> 7) & 0x7F);
            const uint32_t packed = packMessage(0xE7, lsb, msb);
            Midi::MidiEvent event;
            event.setMessage(packed);
            MidiTest::check(counters,
                            event.type() == Midi::MidiEvent::PitchWheel && event.voice() == 7 && event.value() == value,
                            "PitchWheel setMessage decodes value " + std::to_string(value));
            MidiTest::check(counters, event.message() == packed,
                            "PitchWheel message repacks valid data bytes for value " + std::to_string(value));
            Midi::MidiEvent copy;
            copy.setMessage(event.message());
            MidiTest::check(counters, copy.type() == Midi::MidiEvent::PitchWheel && copy.value() == value,
                            "PitchWheel message round trip preserves value " + std::to_string(value));
        }

        const auto fieldsCleared = [](const Midi::MidiEvent &event)
        {
            return event.type() == Midi::MidiEvent::Invalid && event.voice() == -1 && event.note() == -1 &&
                event.velocity() == -1 && event.amount() == -1 && event.number() == -1 && event.value() == -1 &&
                event.numerator() == -1 && event.denominator() == -1 && event.data().empty() &&
                event.message() == 0;
        };
        {
            const unsigned char statuses[] = {0x00, 0x70, 0x7F, 0xF0, 0xFF};
            bool allRejected = true;
            for (const unsigned char status : statuses) {
                Midi::MidiEvent event;
                event.setMessage(packMessage(0xB3, 7, 100));
                event.setMessage(packMessage(status, 0x3C, 0x40));
                allRejected = allRejected && fieldsCleared(event);
            }
            MidiTest::check(counters, allRejected,
                            "setMessage rejects non-channel status bytes and clears prior message fields");
        }
        {
            struct BadData {
                const char *name;
                uint32_t packed;
            };
            const BadData cases[] = {
                {"NoteOff data1", packMessage(0x80, 0x80, 0x40)},
                {"NoteOn data2", packMessage(0x90, 0x3C, 0x80)},
                {"KeyPressure data2", packMessage(0xA0, 0x3C, 0x80)},
                {"ControlChange data1", packMessage(0xB0, 0x80, 0x10)},
                {"ProgramChange data1", packMessage(0xC0, 0x80)},
                {"ChannelPressure data1", packMessage(0xD0, 0x80)},
                {"PitchWheel lsb", packMessage(0xE0, 0x80, 0x40)},
                {"PitchWheel msb", packMessage(0xE0, 0x00, 0x80)},
            };
            bool allRejected = true;
            for (const auto &item : cases) {
                Midi::MidiEvent event;
                event.setMessage(packMessage(0xC4, 120));
                event.setMessage(item.packed);
                allRejected = allRejected && fieldsCleared(event);
            }
            MidiTest::check(counters, allRejected,
                            "setMessage rejects data bytes with the high bit set for every channel message shape");
        }
        {
            Midi::MidiEvent event;
            event.setMessage(packMessage(0xB3, 7, 100));
            event.setMessage(packMessage(0xC4, 120));
            MidiTest::check(counters,
                            event.type() == Midi::MidiEvent::ProgramChange && event.voice() == 4 &&
                                event.number() == 120 && event.value() == -1 && event.note() == -1 &&
                                event.amount() == -1 && event.velocity() == -1 &&
                                event.message() == packMessage(0xC4, 120),
                            "setMessage clears fields from the previous message shape");
            event.setType(Midi::MidiEvent::Meta);
            event.setNumber(Midi::MidiEvent::Tempo);
            event.setData(MidiTest::chars("stale"));
            event.setMessage(packMessage(0x91, 60, 64));
            MidiTest::check(counters,
                            event.type() == Midi::MidiEvent::NoteOn && event.voice() == 1 && event.note() == 60 &&
                                event.velocity() == 64 && event.data().empty() && event.number() == -1 &&
                                event.value() == -1 && event.message() == packMessage(0x91, 60, 64),
                            "setMessage clears stale metadata payload and fields");
            event.setTick(123);
            event.setTrack(4);
            event.setType(Midi::MidiEvent::KeyPressure);
            event.setVoice(2);
            event.setNote(64);
            event.setVelocity(33);
            event.setAmount(99);
            event.setNumber(7);
            event.setValue(100);
            event.setNumerator(3);
            event.setDenominator(8);
            event.setData(MidiTest::chars("stale"));
            event.setMessage(packMessage(0xFF, 0, 0));
            MidiTest::check(counters, fieldsCleared(event) && event.tick() == 123 && event.track() == 4,
                            "an invalid setMessage clears all message fields and preserves tick and track");
            event.setMessage(packMessage(0x9F, 127, 1));
            MidiTest::check(counters,
                            event.type() == Midi::MidiEvent::NoteOn && event.voice() == 15 &&
                                event.message() == packMessage(0x9F, 127, 1) && event.tick() == 123 &&
                                event.track() == 4,
                            "setMessage remains usable after an invalid message");
        }
        {
            Midi::MidiEvent program;
            program.setMessage(packMessage(0xC4, 120, 0x80, 0xFF));
            MidiTest::check(counters,
                            program.type() == Midi::MidiEvent::ProgramChange && program.voice() == 4 &&
                                program.number() == 120 && program.value() == -1 &&
                                program.message() == packMessage(0xC4, 120),
                            "setMessage ignores unused high-bit bytes in a ProgramChange message");
            Midi::MidiEvent pressure;
            pressure.setMessage(packMessage(0xD6, 77, 0x80, 0xFF));
            MidiTest::check(counters,
                            pressure.type() == Midi::MidiEvent::ChannelPressure && pressure.voice() == 6 &&
                                pressure.amount() == 77 && pressure.message() == packMessage(0xD6, 77),
                            "setMessage ignores unused high-bit bytes in a ChannelPressure message");
        }
    }

    void testTempoAndTimeSignatureCreation(Counters &counters) {
        std::cout << "=== Tempo and time signature creation ===" << std::endl;
        Midi::MidiFile midi;
        midi.setFileFormat(0);
        midi.setResolution(480);
        midi.createTrack();

        auto *tempo120 = midi.createTempoEvent(0, 0, 120.0f);
        MidiTest::check(counters, tempo120 != nullptr, "createTempoEvent accepts 120 BPM");
        if (tempo120 != nullptr) {
            MidiTest::check(counters,
                            tempo120->type() == Midi::MidiEvent::Meta && tempo120->number() == Midi::MidiEvent::Tempo &&
                                tempo120->data() == MidiTest::chars({0x07, 0xA1, 0x20}),
                            "tempo 120 BPM encodes 500000 microseconds as 07 A1 20");
            MidiTest::check(counters, near(tempo120->tempo(), 120.0, 0.001), "tempo() decodes 120 BPM");
        }
        auto *tempo240 = midi.createTempoEvent(0, 480, 240.0f);
        MidiTest::check(counters, tempo240 != nullptr && tempo240->data() == MidiTest::chars({0x03, 0xD0, 0x90}),
                        "tempo 240 BPM encodes 250000 microseconds as 03 D0 90");
        auto *tempo60 = midi.createTempoEvent(0, 960, 60.0f);
        MidiTest::check(counters, tempo60 != nullptr && tempo60->data() == MidiTest::chars({0x0F, 0x42, 0x40}),
                        "tempo 60 BPM encodes 1000000 microseconds as 0F 42 40");
        auto *tempo123 = midi.createTempoEvent(0, 1440, 123.0f);
        MidiTest::check(counters,
                        tempo123 != nullptr && tempo123->data().size() == 3 && near(tempo123->tempo(), 123.0, 0.01),
                        "non-integer BPM conversion stays within 0.01 BPM");
        const std::size_t beforeInvalidTempo = midi.events().size();
        const float badTempos[] = {
            0.0f, -10.0f,       std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
            1.0f, 1000000000.0f};
        for (const float tempo : badTempos) {
            auto *created = midi.createTempoEvent(0, 1920, tempo);
            MidiTest::check(counters, created == nullptr,
                            "createTempoEvent rejects invalid BPM " + std::to_string(tempo));
        }
        MidiTest::checkEqual(counters, static_cast<long long>(midi.events().size()),
                             static_cast<long long>(beforeInvalidTempo),
                             "rejected tempo creation does not append events");

        auto *signature44 = midi.createTimeSignatureEvent(0, 0, 4, 4);
        MidiTest::check(counters, signature44 != nullptr && signature44->data() == MidiTest::chars({4, 2, 24, 8}),
                        "createTimeSignatureEvent encodes 4/4 as 04 02 18 08");
        auto *signature68 = midi.createTimeSignatureEvent(0, 480, 6, 8);
        MidiTest::check(counters, signature68 != nullptr && signature68->data() == MidiTest::chars({6, 3, 24, 8}),
                        "createTimeSignatureEvent encodes 6/8 as 06 03 18 08");
        auto *signature11 = midi.createTimeSignatureEvent(0, 960, 1, 1);
        MidiTest::check(counters, signature11 != nullptr && signature11->data() == MidiTest::chars({1, 0, 24, 8}),
                        "createTimeSignatureEvent encodes 1/1 with exponent 0");
        auto *signatureBoundary = midi.createTimeSignatureEvent(0, 1440, 255, 128);
        MidiTest::check(counters,
                        signatureBoundary != nullptr && signatureBoundary->data() == MidiTest::chars({0xFF, 7, 24, 8}),
                        "createTimeSignatureEvent accepts the maximum 8-bit numerator 255 and denominator 128");
        auto *signature256 = midi.createTimeSignatureEvent(0, 1920, 4, 256);
        MidiTest::check(counters, signature256 != nullptr && signature256->data() == MidiTest::chars({4, 8, 24, 8}),
                        "createTimeSignatureEvent supports a 256th-note denominator exponent");
        MidiTest::check(counters,
                        signature44 != nullptr && signature44->numerator() == 4 && signature44->denominator() == 4 &&
                            signature68 != nullptr && signature68->numerator() == 6 &&
                            signature68->denominator() == 8 && signatureBoundary != nullptr &&
                            signatureBoundary->numerator() == 255 && signatureBoundary->denominator() == 128 &&
                            signature256 != nullptr && signature256->numerator() == 4 &&
                            signature256->denominator() == 256,
                        "createTimeSignatureEvent populates numerator and denominator fields");
        {
            const Bytes tsBody =
                MidiTest::bytes({0x00, 0xFF, 0x58, 0x04, 0x03, 0x03, 0x18, 0x08, 0x00, 0xFF, 0x2F, 0x00});
            const Bytes tsFile = MidiTest::smf(0, 480, {tsBody});
            Midi::MidiFile loaded;
            const auto loadedOutcome = MidiTest::loadBytes(loaded, tsFile);
            const auto loadedEvents = loaded.events();
            MidiTest::check(counters,
                            loadedOutcome.loaded && !loadedOutcome.threw && loadedEvents.size() == 1 &&
                                loadedEvents.front()->numerator() == 3 && loadedEvents.front()->denominator() == 8,
                            "loaded TimeSignature meta populates numerator and denominator fields");
        }
        const std::size_t beforeInvalidSignature = midi.events().size();
        struct BadSignature {
            int numerator;
            int denominator;
        };
        const BadSignature badSignatures[] = {{0, 4},  {-1, 4}, {256, 4}, {300, 4}, {4, 0},
                                              {4, -4}, {4, 3},  {4, 6},   {4, 12},  {4, 96}};
        for (const auto &item : badSignatures) {
            auto *created = midi.createTimeSignatureEvent(0, 2400, item.numerator, item.denominator);
            MidiTest::check(counters, created == nullptr,
                            "createTimeSignatureEvent rejects invalid signature " + std::to_string(item.numerator) +
                                "/" + std::to_string(item.denominator));
        }
        MidiTest::checkEqual(counters, static_cast<long long>(midi.events().size()),
                             static_cast<long long>(beforeInvalidSignature),
                             "rejected time signature creation does not append events");

        Midi::MidiEvent invalidTempo;
        invalidTempo.setType(Midi::MidiEvent::Meta);
        invalidTempo.setNumber(Midi::MidiEvent::Tempo);
        invalidTempo.setData(MidiTest::chars({0x00, 0x00, 0x00}));
        MidiTest::check(counters, invalidTempo.tempo() < 0.0f, "zero-microsecond tempo meta is rejected by tempo()");
    }

    void testFileHeadersAndChunks(Counters &counters) {
        std::cout << "=== SMF headers, tracks, and container chunks ===" << std::endl;
        const Bytes minimalBody =
            MidiTest::bytes({0x00, 0x90, 0x3C, 0x64, 0x83, 0x60, 0x80, 0x3C, 0x40, 0x00, 0xFF, 0x2F, 0x00});
        const Bytes minimal = MidiTest::smf(0, 480, {minimalBody});
        {
            Midi::MidiFile midi;
            const auto outcome = MidiTest::loadBytes(midi, minimal);
            MidiTest::check(counters, outcome.loaded && !outcome.threw, "minimal format 0 SMF loads");
            MidiTest::check(counters,
                            midi.fileFormat() == 0 && midi.resolution() == 480 &&
                                midi.divisionType() == Midi::MidiFile::PPQ && midi.tracks().size() == 1,
                            "minimal format 0 SMF exposes format, PPQ, and track count");
            const std::vector<MidiTest::EventSnapshot> expected = {
                makeSnapshot(Midi::MidiEvent::NoteOn, 0, 0, 0, 60, 100),
                makeSnapshot(Midi::MidiEvent::NoteOff, 480, 0, 0, 60, 64),
            };
            checkSnapshot(counters, midi, expected, "minimal SMF decodes NoteOn at 0 and NoteOff at 480");
            MidiTest::checkEqual(counters, midi.trackEndTick(0), 480, "trackEndTick reports the final event tick");
            MidiTest::checkEqual(counters, midi.trackEndTick(99), 0,
                                 "trackEndTick reports zero for an unknown or empty track");
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters,
                            saved.saved && !saved.threw && saved.bytes.size() > 14 &&
                                saved.bytes.compare(0, 4, "MThd") == 0,
                            "minimal SMF saves a non-empty file with MThd");
            Midi::MidiFile reloaded;
            const auto roundTrip = MidiTest::loadStream(reloaded, saved.bytes);
            MidiTest::check(counters, roundTrip.loaded && !roundTrip.threw && MidiTest::snapshot(reloaded) == expected,
                            "minimal SMF save and reload preserves events");
        }
        {
            Bytes file = MidiTest::header(1, 2, 480);
            file[7] = 10;
            MidiTest::append(file, {0xDE, 0xAD, 0xBE, 0xEF});
            MidiTest::appendText(file, "JUNK");
            MidiTest::appendU32(file, 5);
            MidiTest::append(file, {1, 2, 3, 4, 5});
            const Bytes track0 = MidiTest::trackChunk(MidiTest::endOfTrack());
            MidiTest::appendBytes(file, track0);
            const Bytes noteBody = MidiTest::bytes({0x00, 0x90, 0x3C, 0x64, 0x00, 0xFF, 0x2F, 0x00});
            const Bytes track1 = MidiTest::trackChunk(noteBody);
            MidiTest::appendBytes(file, track1);
            MidiTest::appendText(file, "PAD ");
            MidiTest::appendU32(file, 3);
            MidiTest::append(file, {9, 8, 7});
            Midi::MidiFile midi;
            const auto outcome = MidiTest::loadBytes(midi, file);
            MidiTest::check(counters, outcome.loaded && !outcome.threw,
                            "extended header, unknown chunk between tracks, and trailing chunk are accepted");
            MidiTest::check(counters,
                            midi.fileFormat() == 1 && midi.resolution() == 480 && midi.tracks().size() == 2 &&
                                midi.events().size() == 1,
                            "unknown chunks do not count as tracks or events");
        }
        {
            Bytes smfBytes = minimal;
            Bytes rmid;
            MidiTest::appendText(rmid, "RIFF");
            MidiTest::appendU32(rmid, static_cast<uint32_t>(4 + 8 + 4 + (8 + smfBytes.size())));
            MidiTest::appendText(rmid, "RMID");
            MidiTest::appendText(rmid, "LIST");
            MidiTest::appendU32(rmid, 4);
            MidiTest::appendText(rmid, "INFO");
            MidiTest::appendText(rmid, "data");
            MidiTest::appendU32(rmid, static_cast<uint32_t>(smfBytes.size()));
            MidiTest::appendBytes(rmid, smfBytes);
            Midi::MidiFile midi;
            const auto outcome = MidiTest::loadBytes(midi, rmid);
            MidiTest::check(counters, outcome.loaded && !outcome.threw,
                            "RMID container with an intervening RIFF subchunk loads");
            MidiTest::check(counters, midi.fileFormat() == 0 && midi.resolution() == 480 && midi.events().size() == 2,
                            "RMID wrapped SMF keeps header and events");
        }
        {
            const int divisions[] = {0xE828, 0xE728, 0xE328, 0xE228};
            const Midi::MidiFile::DivisionType types[] = {Midi::MidiFile::SMPTE24, Midi::MidiFile::SMPTE25,
                                                          Midi::MidiFile::SMPTE30DROP, Midi::MidiFile::SMPTE30};
            const double secondsPerTick[] = {1.0 / (40.0 * 24.0), 1.0 / (40.0 * 25.0), 1.0 / (40.0 * 29.97),
                                             1.0 / (40.0 * 30.0)};
            for (size_t i = 0; i < 4; ++i) {
                Bytes file;
                MidiTest::appendText(file, "MThd");
                MidiTest::appendU32(file, 6);
                MidiTest::appendU16(file, 0);
                MidiTest::appendU16(file, 1);
                MidiTest::appendU16(file, static_cast<uint16_t>(divisions[i]));
                const Bytes track = MidiTest::trackChunk(MidiTest::endOfTrack());
                MidiTest::appendBytes(file, track);
                Midi::MidiFile midi;
                const auto outcome = MidiTest::loadBytes(midi, file);
                MidiTest::check(counters,
                                outcome.loaded && !outcome.threw && midi.divisionType() == types[i] &&
                                    midi.resolution() == 40,
                                "SMPTE division " + std::to_string(i) + " decodes type and ticks per frame");
                if (outcome.loaded) {
                    MidiTest::check(counters, near(midi.timeFromTick(960), 960.0 * secondsPerTick[i], 1.0e-4),
                                    "SMPTE division " + std::to_string(i) + " converts ticks to seconds");
                    MidiTest::check(counters, near(midi.tickFromTime(1.0f), 1.0 / secondsPerTick[i], 1.0),
                                    "SMPTE division " + std::to_string(i) + " converts seconds to ticks");
                    const auto saved = MidiTest::saveStream(midi);
                    Midi::MidiFile reloaded;
                    const auto roundTrip =
                        saved.saved ? MidiTest::loadStream(reloaded, saved.bytes) : MidiTest::LoadOutcome{};
                    MidiTest::check(counters,
                                    saved.saved && roundTrip.loaded && reloaded.divisionType() == types[i] &&
                                        reloaded.resolution() == 40,
                                    "SMPTE division " + std::to_string(i) + " survives save and reload");
                }
            }
        }
        for (const int ppq : {1, 480, 0x7FFF}) {
            Midi::MidiFile midi;
            midi.setFileFormat(2);
            midi.setResolution(ppq);
            midi.createTrack();
            midi.createTrack();
            const auto saved = MidiTest::saveStream(midi);
            Midi::MidiFile reloaded;
            const auto outcome = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes) : MidiTest::LoadOutcome{};
            MidiTest::check(counters,
                            outcome.loaded && reloaded.fileFormat() == 2 && reloaded.resolution() == ppq &&
                                reloaded.tracks().size() == 2,
                            "format 2 and PPQ " + std::to_string(ppq) + " round trip");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            auto *name = midi.createMetaEvent(0, 0, Midi::MidiEvent::TrackName, MidiTest::chars("lead"));
            MidiTest::check(counters, name != nullptr, "createMetaEvent returns an event");
            auto *sysex = midi.createSysexEvent(0, 0, MidiTest::chars({0xF0, 0x7E, 0x00, 0xF7}));
            MidiTest::check(counters, sysex != nullptr, "createSysexEvent returns an event");
            midi.createLyricEvent(0, 10, MidiTest::chars("ah"));
            midi.createMarkerEvent(0, 20, MidiTest::chars("verse"));
            const auto saved = MidiTest::saveStream(midi);
            Midi::MidiFile reloaded;
            const auto outcome = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes) : MidiTest::LoadOutcome{};
            const bool same = outcome.loaded && MidiTest::snapshot(reloaded) == MidiTest::snapshot(midi);
            MidiTest::check(counters, same, "writer round trips custom meta, lyric, marker, and SysEx events");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            midi.createTempoEvent(0, 0, 120.0f);
            midi.createTimeSignatureEvent(0, 0, 4, 4);
            midi.createNoteOnEvent(0, 0, 0, 60, 100);
            midi.createControlChangeEvent(0, 120, 0, 7, 100);
            midi.createNoteOffEvent(0, 480, 0, 60, 64);
            midi.createPitchWheelEvent(0, 480, 0, 8192);
            const Bytes expected = MidiTest::bytes({
                0x4D, 0x54, 0x68, 0x64, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x01, 0x01, 0xE0, 0x4D,
                0x54, 0x72, 0x6B, 0x00, 0x00, 0x00, 0x24, 0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20, 0x00,
                0xFF, 0x58, 0x04, 0x04, 0x02, 0x18, 0x08, 0x00, 0x90, 0x3C, 0x64, 0x78, 0xB0, 0x07, 0x64,
                0x82, 0x68, 0x80, 0x3C, 0x40, 0x00, 0xE0, 0x00, 0x40, 0x00, 0xFF, 0x2F, 0x00,
            });
            const auto saved = MidiTest::saveStream(midi);
            const std::string expectedString(expected.begin(), expected.end());
            MidiTest::check(counters, saved.saved && !saved.threw && saved.bytes == expectedString,
                            "writer emits the hand-computed SMF bytes for meta, note, control, and pitch-wheel events");
        }
    }

    void testChannelEventsAndRunningStatus(Counters &counters) {
        std::cout << "=== Channel events and running status ===" << std::endl;
        const Bytes body = MidiTest::bytes({
            0x00, 0x90, 0x3C, 0x64, 0x00, 0x3E, 0x50, 0x81, 0x00, 0x3E, 0x00, 0x00, 0x80, 0x3C,
            0x40, 0x00, 0x91, 0x24, 0x40, 0x00, 0xA1, 0x24, 0x21, 0x00, 0xA1, 0x24, 0x22, 0x00,
            0xB1, 0x07, 0x64, 0x00, 0x0A, 0x7F, 0x00, 0xC1, 0x05, 0x00, 0x06, 0x00, 0xD1, 0x2C,
            0x00, 0x2D, 0x00, 0xE1, 0x00, 0x40, 0x82, 0x00, 0x7F, 0x7F, 0x00, 0xFF, 0x2F, 0x00,
        });
        Midi::MidiFile midi;
        const auto outcome = MidiTest::loadBytes(midi, MidiTest::smf(0, 480, {body}));
        MidiTest::check(counters, outcome.loaded && !outcome.threw,
                        "all channel message types and running status load");
        std::vector<MidiTest::EventSnapshot> expected = {
            makeSnapshot(Midi::MidiEvent::NoteOn, 0, 0, 0, 60, 100),
            makeSnapshot(Midi::MidiEvent::NoteOn, 0, 0, 0, 62, 80),
            makeSnapshot(Midi::MidiEvent::NoteOff, 128, 0, 0, 62, 64),
            makeSnapshot(Midi::MidiEvent::NoteOff, 128, 0, 0, 60, 64),
            makeSnapshot(Midi::MidiEvent::NoteOn, 128, 0, 1, 36, 64),
            makeSnapshot(Midi::MidiEvent::KeyPressure, 128, 0, 1, 36, -1, 33),
            makeSnapshot(Midi::MidiEvent::KeyPressure, 128, 0, 1, 36, -1, 34),
            makeSnapshot(Midi::MidiEvent::ControlChange, 128, 0, 1, -1, -1, -1, 7, 100),
            makeSnapshot(Midi::MidiEvent::ControlChange, 128, 0, 1, -1, -1, -1, 10, 127),
            makeSnapshot(Midi::MidiEvent::ProgramChange, 128, 0, 1, -1, -1, -1, 5, -1),
            makeSnapshot(Midi::MidiEvent::ProgramChange, 128, 0, 1, -1, -1, -1, 6, -1),
            makeSnapshot(Midi::MidiEvent::ChannelPressure, 128, 0, 1, -1, -1, 44),
            makeSnapshot(Midi::MidiEvent::ChannelPressure, 128, 0, 1, -1, -1, 45),
            makeSnapshot(Midi::MidiEvent::PitchWheel, 128, 0, 1, -1, -1, -1, -1, 8192),
            makeSnapshot(Midi::MidiEvent::PitchWheel, 384, 0, 1, -1, -1, -1, -1, 16383),
        };
        checkSnapshot(counters, midi, expected,
                      "channel events decode exact fields across running status and delta times");
        const auto saved = MidiTest::saveStream(midi);
        Midi::MidiFile reloaded;
        const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes) : MidiTest::LoadOutcome{};
        MidiTest::check(counters, roundTrip.loaded && MidiTest::snapshot(reloaded) == expected,
                        "all channel events round trip through the writer");

        {
            const Bytes bodyMetaThenData =
                MidiTest::bytes({0x00, 0xFF, 0x01, 0x01, 'A', 0x00, 0x3C, 0x64, 0x00, 0xFF, 0x2F, 0x00});
            Midi::MidiFile file;
            const auto bad = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {bodyMetaThenData}));
            MidiTest::check(counters, !bad.loaded && !bad.threw && file.events().empty(),
                            "running status data after a meta event is rejected");
        }
        {
            const Bytes bodySysexThenData =
                MidiTest::bytes({0x00, 0xF0, 0x02, 0x7E, 0x00, 0x00, 0x3C, 0x64, 0x00, 0xFF, 0x2F, 0x00});
            Midi::MidiFile file;
            const auto bad = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {bodySysexThenData}));
            MidiTest::check(counters, !bad.loaded && !bad.threw && file.events().empty(),
                            "running status data after a SysEx event is rejected");
        }
        {
            const Bytes bodyExplicitAfterMeta =
                MidiTest::bytes({0x00, 0xFF, 0x01, 0x01, 'A', 0x00, 0x90, 0x3C, 0x64, 0x00, 0xFF, 0x2F, 0x00});
            Midi::MidiFile file;
            const auto good = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {bodyExplicitAfterMeta}));
            MidiTest::check(counters, good.loaded && file.events().size() == 2,
                            "meta events do not prevent a later explicit channel status");
        }
        {
            const Bytes track0 = MidiTest::bytes({0x00, 0x90, 0x3C, 0x64, 0x00, 0xFF, 0x2F, 0x00});
            const Bytes track1 = MidiTest::bytes({0x00, 0x3E, 0x64, 0x00, 0xFF, 0x2F, 0x00});
            Midi::MidiFile file;
            const auto bad = MidiTest::loadBytes(file, MidiTest::smf(1, 480, {track0, track1}));
            MidiTest::check(counters, !bad.loaded && !bad.threw && file.events().empty(),
                            "running status does not leak from one track into the next");
        }
        {
            const Bytes bodyNoRunning = MidiTest::bytes({0x00, 0x3C, 0x64, 0x00, 0xFF, 0x2F, 0x00});
            Midi::MidiFile file;
            const auto bad = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {bodyNoRunning}));
            MidiTest::check(counters, !bad.loaded && !bad.threw,
                            "a channel data byte without running status is rejected");
        }
        {
            const Bytes bodySystemCommon = MidiTest::bytes({0x00, 0xF1, 0x00, 0x00, 0xFF, 0x2F, 0x00});
            Midi::MidiFile file;
            const auto bad = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {bodySystemCommon}));
            MidiTest::check(counters, !bad.loaded && !bad.threw,
                            "system common status bytes are rejected in an SMF track");
        }
    }

    void testSysExMetaAndVLQ(Counters &counters) {
        std::cout << "=== SysEx, meta payloads, and VLQ boundaries ===" << std::endl;
        Bytes body;
        MidiTest::append(body, {0x00, 0xFF, 0x03, 0x00});
        MidiTest::append(body, {0x00, 0xFF, 0x05});
        MidiTest::appendVLQ(body, 130);
        body.insert(body.end(), 130, static_cast<unsigned char>('a'));
        MidiTest::append(body, {0x00, 0xFF, 0x06});
        MidiTest::appendVLQ(body, 128);
        for (int i = 0; i < 128; ++i) {
            body.push_back(static_cast<unsigned char>(i));
        }
        MidiTest::append(body, {0x00, 0xFF, 0x7F, 0x03, 0x00, 0x80, 0xFF});
        MidiTest::append(body, {0x00, 0xF0, 0x03, 0x7E, 0x00, 0xF7});
        MidiTest::append(body, {0x00, 0xF7, 0x02, 0x01, 0x02});
        MidiTest::append(body, {0x00, 0xF0, 0x00});
        MidiTest::appendBytes(body, MidiTest::endOfTrack());
        Midi::MidiFile midi;
        const auto outcome = MidiTest::loadBytes(midi, MidiTest::smf(0, 480, {body}));
        MidiTest::check(counters, outcome.loaded && !outcome.threw,
                        "empty, multi-byte, and binary meta and SysEx payloads load");
        const auto events = midi.events();
        MidiTest::checkEqual(counters, static_cast<long long>(events.size()), 7,
                             "all non-EOT meta and SysEx events are stored");
        if (outcome.loaded && events.size() == 7) {
            MidiTest::check(counters, hasMetaEvent(midi, Midi::MidiEvent::TrackName, {}),
                            "zero-length TrackName meta is preserved");
            MidiTest::check(counters, hasMetaEvent(midi, Midi::MidiEvent::Lyric, std::vector<char>(130, 'a')),
                            "130-byte lyric payload with a two-byte VLQ length is preserved");
            std::vector<char> pattern;
            for (int i = 0; i < 128; ++i) {
                pattern.push_back(static_cast<char>(i));
            }
            MidiTest::check(counters, hasMetaEvent(midi, Midi::MidiEvent::Marker, pattern),
                            "128-byte marker payload with binary bytes is preserved");
            MidiTest::check(counters, hasMetaEvent(midi, 0x7F, MidiTest::chars({0x00, 0x80, 0xFF})),
                            "unknown meta type 0x7F with arbitrary bytes is preserved");
            const auto saved = MidiTest::saveStream(midi);
            Midi::MidiFile reloaded;
            const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes) : MidiTest::LoadOutcome{};
            const bool same = roundTrip.loaded && MidiTest::snapshot(reloaded) == MidiTest::snapshot(midi);
            MidiTest::check(counters, same, "meta and SysEx payloads round trip through the writer");
            bool f0Found = false;
            bool f7Found = false;
            bool emptyF0Found = false;
            for (const auto *event : reloaded.events()) {
                if (event->type() != Midi::MidiEvent::SysEx) {
                    continue;
                }
                f0Found = f0Found || event->data() == MidiTest::chars({0xF0, 0x7E, 0x00, 0xF7});
                f7Found = f7Found || event->data() == MidiTest::chars({0xF7, 0x01, 0x02});
                emptyF0Found = emptyF0Found || event->data() == MidiTest::chars({0xF0});
            }
            MidiTest::check(counters, f0Found && f7Found && emptyF0Found,
                            "F0, F7 escape, and zero-length SysEx payloads survive round trip");
        }

        Bytes vlqBody;
        struct Step {
            uint32_t delta;
            int note;
        };
        const Step steps[] = {{0, 60}, {127, 61}, {128, 62}, {16383, 63}, {2097151, 64}, {268435455, 65}};
        int64_t tick = 0;
        std::vector<MidiTest::EventSnapshot> vlqExpected;
        for (const auto &step : steps) {
            MidiTest::appendVLQ(vlqBody, step.delta);
            MidiTest::append(vlqBody, {0x90, step.note, 0x40});
            tick += step.delta;
            vlqExpected.push_back(
                makeSnapshot(Midi::MidiEvent::NoteOn, static_cast<int32_t>(tick), 0, 0, step.note, 64));
        }
        MidiTest::appendBytes(vlqBody, MidiTest::endOfTrack());
        Midi::MidiFile vlqFile;
        const auto vlqOutcome = MidiTest::loadBytes(vlqFile, MidiTest::smf(0, 480, {vlqBody}));
        MidiTest::check(counters, vlqOutcome.loaded && !vlqOutcome.threw,
                        "one- through four-byte VLQ delta times load");
        if (vlqOutcome.loaded) {
            checkSnapshot(counters, vlqFile, vlqExpected, "VLQ boundary values decode to exact absolute ticks");
            const auto saved = MidiTest::saveStream(vlqFile);
            Midi::MidiFile reloaded;
            const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes) : MidiTest::LoadOutcome{};
            MidiTest::check(counters, roundTrip.loaded && MidiTest::snapshot(reloaded) == vlqExpected,
                            "maximum four-byte VLQ delta survives save and reload");
        }

        {
            const Bytes badBody = MidiTest::bytes({0x80, 0x80, 0x80, 0x80, 0x00, 0xFF, 0x2F, 0x00});
            Midi::MidiFile file;
            const auto bad = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {badBody}));
            MidiTest::check(counters, !bad.loaded && !bad.threw && file.events().empty(),
                            "a five-byte VLQ is rejected without throwing");
        }
        {
            Bytes overflowBody;
            for (int i = 0; i < 9; ++i) {
                MidiTest::appendVLQ(overflowBody, 0x0FFFFFFF);
                MidiTest::append(overflowBody, {0x90, static_cast<unsigned char>(60 + i), 0x40});
            }
            MidiTest::appendBytes(overflowBody, MidiTest::endOfTrack());
            Midi::MidiFile file;
            const auto bad = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {overflowBody}));
            MidiTest::check(counters, !bad.loaded && !bad.threw && file.events().empty(),
                            "cumulative delta time overflowing int32 is rejected");
        }
    }

    void testMalformedInputs(Counters &counters) {
        std::cout << "=== Malformed, truncated, and hostile inputs ===" << std::endl;
        const Bytes minimalBody =
            MidiTest::bytes({0x00, 0x90, 0x3C, 0x64, 0x83, 0x60, 0x80, 0x3C, 0x40, 0x00, 0xFF, 0x2F, 0x00});
        const Bytes minimal = MidiTest::smf(0, 480, {minimalBody});
        int badPrefixes = 0;
        int prefixThrows = 0;
        std::string firstPrefixFailure;
        for (size_t length = 0; length < minimal.size(); ++length) {
            const Bytes prefix(minimal.begin(), minimal.begin() + static_cast<std::ptrdiff_t>(length));
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, prefix);
            if (outcome.threw) {
                ++prefixThrows;
            }
            if (outcome.threw || outcome.loaded || !file.events().empty()) {
                ++badPrefixes;
                if (firstPrefixFailure.empty()) {
                    firstPrefixFailure = "cut=" + std::to_string(length) +
                        (outcome.threw ? " threw=" + outcome.error : " loaded=" + std::to_string(outcome.loaded));
                }
            }
        }
        MidiTest::check(counters, badPrefixes == 0,
                        "every strict prefix of a valid SMF is rejected without throwing or partial events" +
                            (badPrefixes == 0 ? std::string()
                                              : " (" + std::to_string(badPrefixes) + " failures, first " +
                                     firstPrefixFailure + ")"));
        MidiTest::check(counters, prefixThrows == 0, "truncated SMF never propagates a stream exception");
        {
            Midi::MidiFile file;
            const Bytes trailing = [&]
            {
                Bytes result = minimal;
                MidiTest::append(result, {0xDE, 0xAD, 0xBE, 0xEF});
                return result;
            }();
            const auto outcome = MidiTest::loadBytes(file, trailing);
            MidiTest::check(counters, outcome.loaded && !outcome.threw && file.events().size() == 2,
                            "bytes after the declared final track are ignored");
        }
        {
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, MidiTest::bytes({'x', 'x', 'x', 'x'}));
            MidiTest::check(counters, !outcome.loaded && !outcome.threw && file.events().empty(),
                            "garbage input is rejected without throwing");
        }
        {
            Midi::MidiFile file;
            Bytes shortHeader = MidiTest::header(0, 1, 480);
            shortHeader[7] = 5;
            MidiTest::append(shortHeader, {0x00, 0x00});
            const auto outcome = MidiTest::loadBytes(file, shortHeader);
            MidiTest::check(counters, !outcome.loaded && !outcome.threw,
                            "an MThd length shorter than six bytes is rejected");
        }
        {
            Bytes bad = MidiTest::header(3, 1, 480);
            const Bytes track = MidiTest::trackChunk(MidiTest::endOfTrack());
            MidiTest::appendBytes(bad, track);
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, bad);
            MidiTest::check(counters, !outcome.loaded && !outcome.threw, "SMF format 3 is rejected");
        }
        {
            Bytes bad = MidiTest::header(0, 1, 0);
            const Bytes track = MidiTest::trackChunk(MidiTest::endOfTrack());
            MidiTest::appendBytes(bad, track);
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, bad);
            MidiTest::check(counters, !outcome.loaded && !outcome.threw, "zero PPQ resolution is rejected");
        }
        for (const int division : {0xE628, 0xE800, 0xE700}) {
            Bytes bad;
            MidiTest::appendText(bad, "MThd");
            MidiTest::appendU32(bad, 6);
            MidiTest::appendU16(bad, 0);
            MidiTest::appendU16(bad, 1);
            MidiTest::appendU16(bad, static_cast<uint16_t>(division));
            const Bytes track = MidiTest::trackChunk(MidiTest::endOfTrack());
            MidiTest::appendBytes(bad, track);
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, bad);
            MidiTest::check(counters, !outcome.loaded && !outcome.threw,
                            "invalid SMPTE division " + std::to_string(division) + " is rejected");
        }
        {
            Bytes bad = MidiTest::header(0, 2, 480);
            const Bytes track = MidiTest::trackChunk(MidiTest::endOfTrack());
            MidiTest::appendBytes(bad, track);
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, bad);
            MidiTest::check(counters, !outcome.loaded && !outcome.threw && file.events().empty(),
                            "a missing declared track is rejected without throwing");
        }
        {
            Bytes bad = MidiTest::header(1, 2, 480);
            const Bytes track0 = MidiTest::trackChunk(MidiTest::bytes({0x00, 0x90}));
            const Bytes track1 =
                MidiTest::trackChunk(MidiTest::bytes({0x00, 0x90, 0x3C, 0x40, 0x00, 0xFF, 0x2F, 0x00}));
            MidiTest::appendBytes(bad, track0);
            MidiTest::appendBytes(bad, track1);
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, bad);
            MidiTest::check(counters, !outcome.loaded && !outcome.threw && file.events().empty(),
                            "a truncated channel message cannot read into the following chunk");
        }
        {
            const Bytes body = MidiTest::bytes({0x00, 0x90, 0x3C, 0x40});
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {body}));
            MidiTest::check(counters, !outcome.loaded && !outcome.threw && file.events().empty(),
                            "a track without an end-of-track event is rejected");
        }
        {
            const Bytes body = MidiTest::bytes({0x00, 0xFF, 0x2F, 0x01, 0x00});
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {body}));
            MidiTest::check(counters, !outcome.loaded && !outcome.threw,
                            "an end-of-track meta event with data is rejected");
        }
        {
            const Bytes body = MidiTest::bytes({0x00, 0xFF, 0x01, 0x05, 'A'});
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {body}));
            MidiTest::check(counters, !outcome.loaded && !outcome.threw, "an incomplete meta payload is rejected");
        }
        {
            const Bytes body = MidiTest::bytes({0x00, 0xF0, 0x05, 0x7E});
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, MidiTest::smf(0, 480, {body}));
            MidiTest::check(counters, !outcome.loaded && !outcome.threw, "an incomplete SysEx payload is rejected");
        }
        {
            const Bytes body = MidiTest::bytes({0x00, 0x90, 0x3C, 0x40, 0x00, 0xFF, 0x2F, 0x00});
            Bytes bad = MidiTest::header(0, 1, 480);
            MidiTest::appendText(bad, "MTrk");
            MidiTest::appendU32(bad, 0x7FFFFFFF);
            MidiTest::appendBytes(bad, body);
            Midi::MidiFile file;
            const auto outcome = MidiTest::loadBytes(file, bad);
            MidiTest::check(counters, !outcome.loaded && !outcome.threw,
                            "a track chunk length larger than the input is rejected");
        }
    }

    void testContainerBoundsAndMutationRobustness(Counters &counters) {
        std::cout << "=== RIFF/RMID container bounds and deterministic mutations ===" << std::endl;
        const Bytes minimalBody =
            MidiTest::bytes({0x00, 0x90, 0x3C, 0x64, 0x83, 0x60, 0x80, 0x3C, 0x40, 0x00, 0xFF, 0x2F, 0x00});
        const Bytes minimal = MidiTest::smf(0, 480, {minimalBody});

        Bytes chunks;
        MidiTest::appendText(chunks, "LIST");
        MidiTest::appendU32(chunks, 5);
        MidiTest::append(chunks, {0x01, 0x02, 0x03, 0x04, 0x05});
        MidiTest::append(chunks, {0x00});
        MidiTest::appendText(chunks, "data");
        MidiTest::appendU32(chunks, static_cast<uint32_t>(minimal.size()));
        MidiTest::appendBytes(chunks, minimal);
        if ((minimal.size() & 1U) != 0) {
            MidiTest::append(chunks, {0x00});
        }
        Bytes paddedRmid;
        MidiTest::appendText(paddedRmid, "RIFF");
        MidiTest::appendU32(paddedRmid, static_cast<uint32_t>(4 + chunks.size()));
        MidiTest::appendText(paddedRmid, "RMID");
        MidiTest::appendBytes(paddedRmid, chunks);

        {
            Midi::MidiFile midi;
            const auto outcome = MidiTest::loadBytes(midi, paddedRmid);
            MidiTest::check(counters,
                            outcome.loaded && !outcome.threw && midi.fileFormat() == 0 &&
                                midi.resolution() == 480 && midi.events().size() == 2,
                            "RMID skips an odd-sized RIFF subchunk and its pad byte before the SMF data chunk");
        }
        {
            Bytes truncated = paddedRmid;
            truncated.resize(truncated.size() - 4);
            Midi::MidiFile midi;
            const auto outcome = MidiTest::loadBytes(midi, truncated);
            MidiTest::check(counters, !outcome.loaded && !outcome.threw && midi.events().empty() && midi.tracks().empty(),
                            "RMID with a truncated data chunk is rejected and leaves the file empty");
        }
        {
            Bytes missingData;
            MidiTest::appendText(missingData, "RIFF");
            MidiTest::appendU32(missingData, static_cast<uint32_t>(4 + 8 + 4));
            MidiTest::appendText(missingData, "RMID");
            MidiTest::appendText(missingData, "LIST");
            MidiTest::appendU32(missingData, 4);
            MidiTest::appendText(missingData, "INFO");
            Midi::MidiFile midi;
            const auto outcome = MidiTest::loadBytes(midi, missingData);
            MidiTest::check(counters, !outcome.loaded && !outcome.threw && midi.events().empty(),
                            "RMID without a data chunk is rejected");
        }

        const unsigned char replacements[] = {0x00, 0x01, 0x7F, 0x80, 0xFF};
        int mutations = 0;
        int throws = 0;
        int partialFailures = 0;
        int roundTripFailures = 0;
        const auto sweep = [&](const Bytes &seed)
        {
            for (std::size_t index = 0; index < seed.size(); ++index) {
                for (const unsigned char replacement : replacements) {
                    if (seed[index] == replacement) {
                        continue;
                    }
                    Bytes mutated = seed;
                    mutated[index] = replacement;
                    ++mutations;
                    Midi::MidiFile file;
                    const auto outcome = MidiTest::loadBytes(file, mutated);
                    if (outcome.threw) {
                        ++throws;
                        continue;
                    }
                    if (!outcome.loaded) {
                        if (!file.events().empty() || !file.tracks().empty()) {
                            ++partialFailures;
                        }
                        continue;
                    }
                    const auto saved = MidiTest::saveStream(file);
                    Midi::MidiFile reloaded;
                    const auto roundTrip =
                        saved.saved ? MidiTest::loadStream(reloaded, saved.bytes) : MidiTest::LoadOutcome{};
                    if (!saved.saved || saved.threw || !roundTrip.loaded || roundTrip.threw ||
                        MidiTest::snapshot(reloaded) != MidiTest::snapshot(file)) {
                        ++roundTripFailures;
                    }
                }
            }
        };
        sweep(minimal);
        sweep(paddedRmid);
        MidiTest::check(counters, mutations > 0, "deterministic mutation corpus was generated");
        MidiTest::check(counters, throws == 0, "single-byte SMF and RMID mutations never throw");
        MidiTest::check(counters, partialFailures == 0, "rejected mutations leave no partial tracks or events");
        MidiTest::check(counters, roundTripFailures == 0,
                        "every accepted mutation saves and reloads with the same event snapshot");
    }

    struct TempDirectory {
        std::filesystem::path path;

        TempDirectory() {
#ifdef _WIN32
            const auto processId = static_cast<long long>(_getpid());
#else
            const auto processId = static_cast<long long>(getpid());
#endif
            static std::atomic<unsigned long long> counter{0};
            std::error_code error;
            const auto base = std::filesystem::temp_directory_path(error);
            if (error) {
                return;
            }
            path = base /
                ("wolf-midi-synthetic-tests-" + std::to_string(processId) + "-" + std::to_string(counter.fetch_add(1)));
            std::filesystem::create_directories(path, error);
            if (error) {
                path.clear();
            }
        }

        ~TempDirectory() {
            if (path.empty()) {
                return;
            }
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    };

    void testStreamStateAndFileSafety(Counters &counters) {
        std::cout << "=== Stream state and file safety ===" << std::endl;
        const Bytes firstBody = MidiTest::bytes({0x00, 0x90, 0x3C, 0x64, 0x00, 0xFF, 0x2F, 0x00});
        const Bytes secondBody = MidiTest::bytes({0x00, 0x91, 0x40, 0x50, 0x00, 0xFF, 0x2F, 0x00});
        const std::string firstBytes = [&]
        {
            const Bytes data = MidiTest::smf(0, 480, {firstBody});
            return std::string(data.begin(), data.end());
        }();
        const std::string secondBytes = [&]
        {
            const Bytes data = MidiTest::smf(0, 480, {secondBody});
            return std::string(data.begin(), data.end());
        }();
        {
            Midi::MidiFile midi;
            auto loaded = MidiTest::loadStream(midi, firstBytes);
            MidiTest::check(counters, loaded.loaded && midi.events().size() == 1, "stream load parses the first file");
            loaded = MidiTest::loadStream(midi, secondBytes);
            const bool onlySecond = loaded.loaded && !loaded.threw && midi.events().size() == 1 &&
                midi.events().front()->voice() == 1 && midi.events().front()->note() == 64;
            MidiTest::check(counters, onlySecond, "a second stream load replaces the previous events and tracks");
            const auto bad = MidiTest::loadStream(midi, "not a midi file");
            MidiTest::check(counters, !bad.loaded && !bad.threw && midi.events().empty() && midi.tracks().empty(),
                            "a failed stream load clears the previous state and does not throw");
            const int track = midi.createTrack();
            midi.createNoteOffEvent(track, 480, 0, 60);
            midi.createNoteOnEvent(track, 0, 0, 60, 100);
            const auto events = midi.events();
            bool sorted = true;
            int32_t previous = 0;
            for (const auto *event : events) {
                sorted = sorted && event->tick() >= previous;
                previous = event->tick();
            }
            MidiTest::check(counters, sorted, "event ordering remains active after a failed load");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            midi.createNoteOnEvent(0, 0, 0, 60, 100);
            const auto bad = MidiTest::loadStream(midi, "; truncated garbage");
            MidiTest::check(counters, !bad.loaded && !bad.threw && midi.events().empty(),
                            "a failed stream load does not leave earlier midi events behind");
        }
        {
            const std::ios::iostate states[] = {std::ios::failbit, std::ios::badbit, std::ios::eofbit};
            for (const auto state : states) {
                Midi::MidiFile midi;
                midi.setResolution(480);
                midi.createTrack();
                midi.createNoteOnEvent(0, 0, 0, 60, 100);
                std::istringstream failed(firstBytes);
                failed.setstate(state);
                bool threw = false;
                bool loaded = true;
                try {
                    loaded = midi.load(failed);
                }
                catch (...) {
                    threw = true;
                }
                MidiTest::check(counters, !threw && !loaded && midi.events().empty() && midi.tracks().empty(),
                                "load rejects a stream that was already in a failed or eof state");
            }
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            midi.createNoteOnEvent(0, 0, 0, 60, 100);
            std::ostringstream out(std::ios::binary | std::ios::out);
            out.setstate(std::ios::badbit);
            bool threw = false;
            bool saved = true;
            try {
                saved = midi.save(out);
            }
            catch (...) {
                threw = true;
            }
            MidiTest::check(counters, !threw && !saved, "save to a failed stream returns false without throwing");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            midi.createNoteOnEvent(0, 0, 0, 60, 100);
            ShortWriteBuffer buffer(10);
            std::ostream out(&buffer);
            bool threw = false;
            bool saved = true;
            try {
                saved = midi.save(out);
            }
            catch (...) {
                threw = true;
            }
            MidiTest::check(counters, !threw && !saved && buffer.str().size() == 10,
                            "save reports failure when the output stream accepts only part of the file");
        }
        {
            struct InvalidCase {
                const char *name;
                int voice;
                int note;
                int velocity;
                int pitchValue;
                bool emptySysex;
            };
            const InvalidCase cases[] = {
                {"note 128", 0, 128, 64, -1, false},
                {"velocity 128", 0, 60, 128, -1, false},
                {"voice 16", 16, 60, 64, -1, false},
                {"pitch value 16384", 0, -1, -1, 16384, false},
                {"negative pitch value", 0, -1, -1, -16384, false},
                {"empty SysEx data", 0, -1, -1, -1, true},
            };
            for (const auto &item : cases) {
                Midi::MidiFile midi;
                midi.setFileFormat(0);
                midi.setResolution(480);
                midi.createTrack();
                auto *event = new Midi::MidiEvent();
                event->setTrack(0);
                if (item.emptySysex) {
                    event->setType(Midi::MidiEvent::SysEx);
                } else if (item.pitchValue == -1) {
                    event->setType(Midi::MidiEvent::NoteOn);
                    event->setVoice(item.voice);
                    event->setNote(item.note);
                    event->setVelocity(item.velocity);
                } else {
                    event->setType(Midi::MidiEvent::PitchWheel);
                    event->setVoice(item.voice);
                    event->setValue(item.pitchValue);
                }
                midi.addEvent(0, event);
                const auto saved = MidiTest::saveStream(midi);
                MidiTest::check(counters, !saved.threw && !saved.saved,
                                std::string("save rejects manually assigned invalid event field: ") + item.name);
            }
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            auto *note = midi.createNoteOnEvent(0, 0, 0, 60, 100);
            MidiTest::check(counters, note != nullptr, "setup event for oversized delta rejection");
            if (note != nullptr) {
                note->setTick(0x10000000);
            }
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters, !saved.threw && !saved.saved,
                            "save rejects a delta time above the 28-bit VLQ limit");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            auto *note = midi.createNoteOnEvent(0, 0, 0, 60, 100);
            if (note != nullptr) {
                note->setTick(-1);
            }
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters, !saved.threw && !saved.saved, "save rejects a negative event tick");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            auto *event = new Midi::MidiEvent();
            event->setType(Midi::MidiEvent::Meta);
            event->setNumber(0x2F);
            event->setTrack(0);
            midi.addEvent(0, event);
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters, !saved.threw && !saved.saved,
                            "save rejects a user-created end-of-track meta event");
        }
        {
            Midi::MidiFile midi;
            midi.setResolution(480);
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters, !saved.threw && !saved.saved, "save rejects a file with no tracks");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            midi.createTrack();
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters, !saved.threw && !saved.saved, "save rejects format 0 with multiple tracks");
        }

        TempDirectory temp;
        const std::filesystem::path validPath = temp.path / "valid.mid";
        const std::filesystem::path copyPath = temp.path / "copy.mid";
        Midi::MidiFile valid;
        valid.setFileFormat(0);
        valid.setResolution(480);
        valid.createTrack();
        valid.createNoteOnEvent(0, 0, 0, 60, 100);
        {
            const auto saved = [&]
            {
                bool ok = false;
                bool threw = false;
                try {
                    ok = valid.save(validPath);
                }
                catch (...) {
                    threw = true;
                }
                MidiTest::LoadOutcome outcome;
                outcome.loaded = ok;
                outcome.threw = threw;
                return outcome;
            }();
            MidiTest::check(counters, saved.loaded && !saved.threw, "save to a filesystem path succeeds");
            Midi::MidiFile loaded;
            const auto loadedOutcome = [&]
            {
                MidiTest::LoadOutcome outcome;
                try {
                    outcome.loaded = loaded.load(validPath);
                }
                catch (...) {
                    outcome.threw = true;
                }
                return outcome;
            }();
            MidiTest::check(counters,
                            loadedOutcome.loaded && !loadedOutcome.threw &&
                                MidiTest::snapshot(loaded) == MidiTest::snapshot(valid),
                            "saved path reloads to the same event list");
        }
        {
            const std::string previousContent = "previous good file contents";
            {
                std::ofstream out(copyPath, std::ios::binary);
                out.write(previousContent.data(), static_cast<std::streamsize>(previousContent.size()));
            }
            Midi::MidiFile invalid;
            invalid.setFileFormat(0);
            invalid.setResolution(480);
            invalid.createTrack();
            auto *invalidNote = invalid.createNoteOnEvent(0, 0, 0, 60, 100);
            MidiTest::check(counters, invalidNote != nullptr, "setup event for invalid path-save fixture");
            if (invalidNote != nullptr) {
                invalidNote->setNote(128);
            }
            bool threw = false;
            bool saved = true;
            try {
                saved = invalid.save(copyPath);
            }
            catch (...) {
                threw = true;
            }
            const std::string after = [&]
            {
                std::ifstream in(copyPath, std::ios::binary);
                return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }();
            MidiTest::check(counters, !threw && !saved && after == previousContent,
                            "failed path save preserves the previous destination file");
        }
        {
            const std::filesystem::path directoryTarget = temp.path / "target-dir";
            std::filesystem::create_directory(directoryTarget);
            bool threw = false;
            bool saved = true;
            try {
                saved = valid.save(directoryTarget);
            }
            catch (...) {
                threw = true;
            }
            MidiTest::check(counters, !threw && !saved && std::filesystem::is_directory(directoryTarget),
                            "saving onto an existing directory returns false and leaves the directory intact");
        }
        {
            bool threw = false;
            bool saved = true;
            try {
                saved = valid.save(temp.path / "missing-parent" / "out.mid");
            }
            catch (...) {
                threw = true;
            }
            MidiTest::check(counters, !threw && !saved,
                            "saving into a missing directory returns false without throwing");
        }
        {
            Midi::MidiFile midi;
            midi.setResolution(480);
            midi.createTrack();
            midi.createNoteOnEvent(0, 0, 0, 60, 100);
            bool threw = false;
            bool loaded = true;
            try {
                loaded = midi.load(temp.path / "does-not-exist.mid");
            }
            catch (...) {
                threw = true;
            }
            MidiTest::check(counters, !threw && !loaded && midi.events().empty(),
                            "loading a missing path returns false without throwing and clears prior state");
            const int restoredTrack = midi.createTrack();
            auto *restored = midi.createNoteOnEvent(restoredTrack, 0, 0, 60, 100);
            MidiTest::check(counters, restored != nullptr && midi.tracks().size() == 1 && midi.events().size() == 1,
                            "a MidiFile accepts new events again after a failed path load");
            bool overwriteThrew = false;
            bool overwriteSaved = true;
            try {
                valid.createNoteOffEvent(0, 480, 0, 60, 64);
                overwriteSaved = valid.save(validPath);
            }
            catch (...) {
                overwriteThrew = true;
            }
            Midi::MidiFile overwritten;
            const bool overwriteLoaded = overwriteSaved ? overwritten.load(validPath) : false;
            MidiTest::check(counters,
                            !overwriteThrew && overwriteSaved && overwriteLoaded &&
                                MidiTest::snapshot(overwritten) == MidiTest::snapshot(valid),
                            "path save replaces an existing file with a complete valid MIDI file");
            bool strayTemporary = false;
            std::error_code iterationError;
            for (const auto &entry : std::filesystem::directory_iterator(temp.path, iterationError)) {
                if (entry.path().filename().string().find(".tmp-") != std::string::npos) {
                    strayTemporary = true;
                }
            }
            MidiTest::check(counters, !strayTemporary,
                            "successful and failed path saves do not leave temporary files behind");
        }
    }

    void testTimeConversion(Counters &counters) {
        std::cout << "=== Tempo and time conversion ===" << std::endl;
        {
            Midi::MidiFile midi;
            midi.setResolution(480);
            MidiTest::check(counters,
                            near(midi.timeFromTick(0), 0.0) && near(midi.timeFromTick(240), 0.25) &&
                                near(midi.timeFromTick(480), 0.5) && near(midi.timeFromTick(960), 1.0),
                            "default 120 BPM at PPQ 480 converts ticks to seconds");
            MidiTest::check(counters,
                            midi.tickFromTime(0.0f) == 0 && midi.tickFromTime(0.25f) == 240 &&
                                midi.tickFromTime(0.5f) == 480 && midi.tickFromTime(1.0f) == 960,
                            "default 120 BPM at PPQ 480 converts seconds to ticks");
            midi.setResolution(0);
            MidiTest::check(counters, midi.timeFromTick(480) < 0.0f && midi.tickFromTime(0.5f) < 0,
                            "PPQ conversion rejects a zero resolution");
            MidiTest::check(counters, midi.beatFromTick(480) < 0.0f && midi.tickFromBeat(1.0f) < 0,
                            "PPQ beat conversion rejects a zero resolution");
        }
        {
            Midi::MidiFile midi;
            midi.setDivisionType(Midi::MidiFile::SMPTE24);
            midi.setResolution(40);
            const float nan = std::numeric_limits<float>::quiet_NaN();
            const float infinity = std::numeric_limits<float>::infinity();
            MidiTest::check(counters,
                            midi.tickFromTime(nan) == -1 && midi.tickFromTime(infinity) == -1 &&
                                midi.tickFromTime(-infinity) == -1 && midi.tickFromTime(1.0e30f) == -1 &&
                                midi.tickFromTime(-1.0e30f) == -1,
                            "SMPTE tickFromTime rejects non-finite and out-of-range inputs");
            MidiTest::check(counters,
                            midi.tickFromBeat(nan) == -1 && midi.tickFromBeat(infinity) == -1 &&
                                midi.tickFromBeat(1.0e30f) == -1,
                            "SMPTE tickFromBeat rejects non-finite and out-of-range inputs");
            midi.setResolution(0);
            MidiTest::check(counters,
                            midi.timeFromTick(960) == -1.0f && midi.tickFromTime(1.0f) == -1 &&
                                midi.beatFromTick(960) < 0.0f && midi.tickFromBeat(1.0f) == -1,
                            "SMPTE conversion rejects a zero ticks-per-frame resolution");
            const Midi::MidiFile::DivisionType smpteTypes[] = {Midi::MidiFile::SMPTE24, Midi::MidiFile::SMPTE25,
                                                               Midi::MidiFile::SMPTE30DROP, Midi::MidiFile::SMPTE30};
            bool invalidResolutionsRejected = true;
            for (const auto type : smpteTypes) {
                midi.setDivisionType(type);
                for (const int resolution : {0, -1}) {
                    midi.setResolution(resolution);
                    invalidResolutionsRejected = invalidResolutionsRejected &&
                        midi.timeFromTick(0) == -1.0f && midi.timeFromTick(1) == -1.0f &&
                        midi.timeFromTick(960) == -1.0f;
                }
            }
            MidiTest::check(counters, invalidResolutionsRejected,
                            "timeFromTick rejects zero and negative resolution for every SMPTE division");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(1);
            midi.setResolution(480);
            midi.createTrack();
            midi.createTempoEvent(0, 960, 240.0f);
            midi.createTempoEvent(0, 0, 120.0f);
            midi.createTempoEvent(0, 480, 60.0f);
            MidiTest::check(counters,
                            near(midi.timeFromTick(240), 0.25) && near(midi.timeFromTick(480), 0.5) &&
                                near(midi.timeFromTick(720), 1.0) && near(midi.timeFromTick(960), 1.5) &&
                                near(midi.timeFromTick(1440), 1.75),
                            "piecewise tempo map converts ticks to seconds");
            MidiTest::check(counters,
                            midi.tickFromTime(0.25f) == 240 && midi.tickFromTime(0.5f) == 480 &&
                                midi.tickFromTime(1.0f) == 720 && midi.tickFromTime(1.5f) == 960 &&
                                midi.tickFromTime(1.75f) == 1440,
                            "piecewise tempo map converts seconds to ticks");
            const auto saved = MidiTest::saveStream(midi);
            Midi::MidiFile reloaded;
            const auto outcome = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes) : MidiTest::LoadOutcome{};
            MidiTest::check(
                counters, outcome.loaded && near(reloaded.timeFromTick(720), 1.0) && reloaded.tickFromTime(1.5f) == 960,
                "tempo map conversion survives save and reload");
        }
        {
            Midi::MidiFile midi;
            midi.setResolution(480);
            midi.createTrack();
            midi.createMetaEvent(0, 0, Midi::MidiEvent::Tempo, MidiTest::chars({0, 0, 0}));
            MidiTest::check(counters, near(midi.timeFromTick(480), 0.5) && midi.tickFromTime(0.5f) == 480,
                            "invalid zero tempo meta is ignored by time conversion");
        }
    }

    void testEventManagement(Counters &counters) {
        std::cout << "=== Event and track management ===" << std::endl;
        MidiTest::check(counters,
                        !std::is_copy_constructible<Midi::MidiFile>::value &&
                            !std::is_copy_assignable<Midi::MidiFile>::value &&
                            std::is_nothrow_move_constructible<Midi::MidiFile>::value &&
                            std::is_nothrow_move_assignable<Midi::MidiFile>::value,
                        "MidiFile is non-copyable and nothrow movable");
        {
            Midi::MidiFile source;
            source.setFileFormat(0);
            source.setResolution(480);
            source.createTrack();
            source.createTempoEvent(0, 0, 60.0f);
            source.createNoteOnEvent(0, 0, 0, 60, 100);
            Midi::MidiFile moved(std::move(source));
            MidiTest::check(counters,
                            moved.fileFormat() == 0 && moved.resolution() == 480 && moved.tracks().size() == 1 &&
                                moved.events().size() == 2 && near(moved.timeFromTick(480), 1.0) &&
                                source.events().empty() && source.tracks().empty(),
                            "moving a MidiFile transfers events, tracks, and tempo lookup state");
            Midi::MidiFile target;
            target.setResolution(480);
            target.createTrack();
            target.createNoteOnEvent(0, 0, 0, 50, 100);
            target = std::move(moved);
            MidiTest::check(counters,
                            target.fileFormat() == 0 && target.resolution() == 480 && target.tracks().size() == 1 &&
                                target.events().size() == 2 && near(target.timeFromTick(480), 1.0) &&
                                moved.events().empty() && moved.tracks().empty(),
                            "move assignment replaces the destination and leaves the source empty");
            Midi::MidiFile &self = target;
            target = std::move(self);
            MidiTest::check(counters, target.events().size() == 2 && target.tracks().size() == 1,
                            "self move assignment preserves the file");
            source.setResolution(480);
            source.createTrack();
            source.createNoteOnEvent(0, 0, 0, 62, 100);
            MidiTest::check(counters, source.events().size() == 1 && source.tracks().size() == 1,
                            "a moved-from MidiFile can be reused");
        }
        {
            Midi::MidiFile midi;
            midi.setResolution(480);
            midi.createTrack();
            auto *owned = midi.createNoteOnEvent(0, 120, 0, 60, 100);
            auto *manual = new Midi::MidiEvent();
            manual->setType(Midi::MidiEvent::NoteOn);
            manual->setTrack(0);
            manual->setVoice(0);
            manual->setNote(62);
            manual->setVelocity(90);
            midi.addEvent(0, manual);
            midi.addEvent(0, nullptr);
            midi.addEvent(480, manual);
            const auto events = midi.events();
            MidiTest::check(counters,
                            events.size() == 2 && events.front() == manual && events.back() == owned &&
                                manual->tick() == 0,
                            "addEvent ignores nullptr and duplicate pointers without changing an owned event");
            midi.removeEvent(manual);
            midi.removeEvent(nullptr);
            MidiTest::check(counters, midi.events().size() == 1 && midi.events().front() == owned,
                            "removeEvent detaches one event without deleting it");
            delete manual;
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            auto *meta = midi.createMetaEvent(0, 0, 0x01, MidiTest::chars({0x0F, 0x42, 0x40}));
            midi.sort();
            MidiTest::check(counters, near(midi.timeFromTick(480), 0.5),
                            "text meta with tempo-shaped bytes does not affect time conversion");
            meta->setNumber(Midi::MidiEvent::Tempo);
            midi.sort();
            MidiTest::check(counters, near(midi.timeFromTick(480), 1.0),
                            "sort rebuilds the tempo index after a meta event becomes a tempo event");
            const auto saved = MidiTest::saveStream(midi);
            Midi::MidiFile reloaded;
            const auto loaded = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes) : MidiTest::LoadOutcome{};
            MidiTest::check(counters, loaded.loaded && near(reloaded.timeFromTick(480), 1.0),
                            "tempo index rebuilt from edited fields matches save and reload");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(1);
            midi.setResolution(480);
            midi.createTrack();
            midi.createTrack();
            auto *tempo = midi.createTempoEvent(0, 0, 60.0f);
            MidiTest::check(counters, near(midi.timeFromTick(480), 1.0), "track-0 tempo event is initially indexed");
            tempo->setTrack(1);
            midi.sort();
            MidiTest::check(counters, near(midi.timeFromTick(480), 0.5),
                            "sort drops a tempo event that moved off track 0 from the tempo index");
            const auto saved = MidiTest::saveStream(midi);
            Midi::MidiFile reloaded;
            const auto loaded = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes) : MidiTest::LoadOutcome{};
            MidiTest::check(counters, loaded.loaded && near(reloaded.timeFromTick(480), 0.5),
                            "time conversion after moving a tempo event matches save and reload");
        }
        {
            Midi::MidiFile midi;
            midi.setResolution(480);
            const int track0 = midi.createTrack();
            const int track1 = midi.createTrack();
            MidiTest::check(counters, track0 == 0 && track1 == 1, "createTrack assigns sequential track identifiers");
            auto *tempo = midi.createTempoEvent(0, 0, 60.0f);
            auto *note = midi.createNoteOnEvent(1, 0, 0, 60, 100);
            midi.removeTrack(0);
            MidiTest::check(counters, midi.tracks().size() == 1 && midi.tracks().front() == 1,
                            "removeTrack removes only the requested track identifier");
            MidiTest::check(counters, midi.events().size() == 1 && midi.events().front() == note,
                            "removeTrack removes events owned by that track");
            (void)tempo;
            const int track2 = midi.createTrack();
            MidiTest::check(counters, track2 == 2 && midi.tracks().size() == 2,
                            "createTrack after removeTrack does not reuse or duplicate an existing identifier");
            MidiTest::check(counters, near(midi.timeFromTick(480), 0.5),
                            "removed tempo events no longer affect time conversion");
        }
        {
            Midi::MidiFile midi;
            midi.setResolution(480);
            midi.createTrack();
            auto *tempo = midi.createTempoEvent(0, 0, 60.0f);
            tempo->setTrack(1);
            midi.removeEvent(tempo);
            MidiTest::check(counters, near(midi.timeFromTick(480), 0.5),
                            "removeEvent removes a tempo from the tempo index even after its fields changed");
            delete tempo;
        }
        {
            Midi::MidiFile midi;
            midi.setResolution(480);
            midi.createTrack();
            midi.createNoteOnEvent(0, 240, 0, 60, 100);
            midi.createNoteOnEvent(0, 0, 0, 62, 100);
            const auto events = midi.events();
            MidiTest::check(counters, events.size() == 2 && events.front()->tick() == 0 && events.back()->tick() == 240,
                            "addEvent keeps the event list ordered by tick");
            midi.createNoteOnEvent(0, 0, 0, 64, 100);
            const auto sameTick = midi.eventsForTrack(0);
            MidiTest::check(counters,
                            sameTick.size() == 3 && sameTick[0]->note() == 62 && sameTick[1]->note() == 64 &&
                                sameTick[2]->note() == 60,
                            "same-tick events preserve insertion order");
            auto *moved = midi.createNoteOnEvent(0, 480, 0, 67, 100);
            moved->setTick(0);
            midi.sort();
            const auto sorted = midi.eventsForTrack(0);
            MidiTest::check(counters,
                            sorted.size() == 4 && sorted[0]->note() == 62 && sorted[1]->note() == 64 &&
                                sorted[2]->note() == 67 && sorted[3]->note() == 60,
                            "sort restores tick order after an event tick changes");
            auto *voiceEvent = midi.createVoiceEvent(0, 96, packMessage(0xE3, 0x7F, 0x7F));
            MidiTest::check(counters,
                            voiceEvent != nullptr && voiceEvent->type() == Midi::MidiEvent::PitchWheel &&
                                voiceEvent->voice() == 3 && voiceEvent->value() == 16383,
                            "createVoiceEvent decodes a packed PitchWheel message");
            const auto voiceThree = midi.events(3);
            MidiTest::check(counters, voiceThree.size() == 1 && voiceThree.front() == voiceEvent,
                            "events(voice) selects events by voice");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            midi.createTempoEvent(0, 0, 120.0f);
            midi.createMetaEvent(0, 0, Midi::MidiEvent::TrackName, MidiTest::chars("only-name"));
            Midi::MidiFile *split = midi.oneTrackPerVoice();
            MidiTest::check(counters, split != nullptr, "oneTrackPerVoice accepts format 0 with only meta events");
            if (split != nullptr) {
                MidiTest::check(counters,
                                split->fileFormat() == 1 && split->tracks().size() == 2 &&
                                    split->eventsForTrack(0).size() == 1 && split->eventsForTrack(1).size() == 1,
                                "oneTrackPerVoice keeps meta on track 0 and places TrackName on an existing track");
                delete split;
            }
            Midi::MidiFile format1;
            format1.setFileFormat(1);
            format1.createTrack();
            MidiTest::check(counters, format1.oneTrackPerVoice() == nullptr,
                            "oneTrackPerVoice returns null for non-format-0 files");
        }
    }

    void testTrackEndTicks(Counters &counters) {
        std::cout << "=== Track ending ticks and trailing silence ===" << std::endl;
        const auto byteString = [](const Bytes &data) { return std::string(data.begin(), data.end()); };
        const auto endTicksAre = [&counters](const Midi::MidiFile &file, const std::vector<int32_t> &expected,
                                             const std::string &what)
        {
            bool matches = file.tracks().size() == expected.size();
            if (matches) {
                std::size_t index = 0;
                for (const int track : file.tracks()) {
                    if (file.trackEndTick(track) != expected[index++]) {
                        matches = false;
                    }
                }
            }
            MidiTest::check(counters, matches, what);
        };

        const Bytes issueBody = MidiTest::bytes({0x00, 0x90, 0x3C, 0x40, 0x83, 0x60, 0x80, 0x3C, 0x40,
                                                 0x83, 0x60, 0xFF, 0x2F, 0x00});
        const Bytes issueFile = MidiTest::smf(0, 480, {issueBody});
        {
            Midi::MidiFile midi;
            const auto loaded = MidiTest::loadBytes(midi, issueFile);
            MidiTest::check(counters,
                            loaded.loaded && !loaded.threw && midi.events().size() == 2 &&
                                midi.trackEndTick(0) == 960,
                            "loaded trailing silence sets the track ending tick to the EOT tick");
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters, saved.saved && !saved.threw && saved.bytes == byteString(issueFile),
                            "minimal trailing-silence sample saves with its final delta of 480 ticks");
            Midi::MidiFile reloaded;
            const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes)
                                                : MidiTest::LoadOutcome{};
            MidiTest::check(counters,
                            roundTrip.loaded && !roundTrip.threw && reloaded.trackEndTick(0) == 960 &&
                                reloaded.events().size() == 2,
                            "reloaded trailing silence keeps the track ending tick at 960");
        }
        {
            const Bytes emptyBody = MidiTest::bytes({0x83, 0x60, 0xFF, 0x2F, 0x00});
            const Bytes emptyFile = MidiTest::smf(0, 480, {emptyBody});
            Midi::MidiFile midi;
            const auto loaded = MidiTest::loadBytes(midi, emptyFile);
            MidiTest::check(counters,
                            loaded.loaded && midi.events().empty() && midi.trackEndTick(0) == 480,
                            "a track containing only a delayed EOT exposes its exact length");
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters, saved.saved && saved.bytes == byteString(emptyFile),
                            "a track containing only a delayed EOT saves the same final delta");
            Midi::MidiFile reloaded;
            const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes)
                                                : MidiTest::LoadOutcome{};
            MidiTest::check(counters,
                            roundTrip.loaded && reloaded.events().empty() && reloaded.trackEndTick(0) == 480,
                            "an empty loaded track keeps its delayed ending tick after save and reload");
        }
        {
            const Bytes coincidentBody = MidiTest::bytes({0x00, 0x90, 0x3C, 0x40, 0x83, 0x60, 0x80, 0x3C,
                                                          0x40, 0x00, 0xFF, 0x2F, 0x00});
            Midi::MidiFile midi;
            const auto loaded = MidiTest::loadBytes(midi, MidiTest::smf(0, 480, {coincidentBody}));
            const auto trackEvents = midi.eventsForTrack(0);
            Midi::MidiEvent *last = trackEvents.empty() ? nullptr : trackEvents.back();
            if (last != nullptr) {
                midi.removeEvent(last);
                delete last;
            }
            MidiTest::check(counters,
                            loaded.loaded && last != nullptr && midi.events().size() == 1 &&
                                midi.trackEndTick(0) == 480,
                            "a loaded EOT tick is retained even when it equals the last event tick");
            const auto saved = MidiTest::saveStream(midi);
            Midi::MidiFile reloaded;
            const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes)
                                                : MidiTest::LoadOutcome{};
            MidiTest::check(counters,
                            roundTrip.loaded && reloaded.events().size() == 1 &&
                                reloaded.trackEndTick(0) == 480,
                            "removing the last event from a loaded track keeps its original ending tick");
        }
        {
            Bytes conductor;
            MidiTest::appendVLQ(conductor, 0);
            MidiTest::append(conductor, {0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20});
            MidiTest::append(conductor, {0x83, 0x60, 0xFF, 0x2F, 0x00});
            Bytes second;
            MidiTest::appendVLQ(second, 0);
            MidiTest::append(second, {0x90, 0x3C, 0x40});
            MidiTest::appendVLQ(second, 96);
            MidiTest::append(second, {0x80, 0x3C, 0x40});
            MidiTest::appendVLQ(second, 864);
            MidiTest::append(second, {0xFF, 0x2F, 0x00});
            Bytes third;
            MidiTest::appendVLQ(third, 192);
            MidiTest::append(third, {0x91, 0x40, 0x50});
            MidiTest::appendVLQ(third, 48);
            MidiTest::append(third, {0xFF, 0x2F, 0x00});
            const Bytes file = MidiTest::smf(1, 480, {conductor, second, third});
            Midi::MidiFile midi;
            const auto loaded = MidiTest::loadBytes(midi, file);
            MidiTest::check(counters, loaded.loaded && !loaded.threw && midi.fileFormat() == 1,
                            "a format 1 file with different track endings loads");
            endTicksAre(midi, {480, 960, 240}, "format 1 tracks keep independent ending ticks");
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters, saved.saved && saved.bytes == byteString(file),
                            "format 1 tracks save their distinct ending deltas in order");
            Midi::MidiFile reloaded;
            const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes)
                                                : MidiTest::LoadOutcome{};
            MidiTest::check(counters, roundTrip.loaded, "format 1 ending ticks reload successfully");
            endTicksAre(reloaded, {480, 960, 240}, "format 1 ending ticks survive save and reload");
        }
        {
            Bytes emptyPattern;
            MidiTest::appendVLQ(emptyPattern, 120);
            MidiTest::append(emptyPattern, {0xFF, 0x2F, 0x00});
            Bytes pattern;
            MidiTest::appendVLQ(pattern, 0);
            MidiTest::append(pattern, {0x91, 0x40, 0x50});
            MidiTest::appendVLQ(pattern, 300);
            MidiTest::append(pattern, {0x81, 0x40, 0x50});
            MidiTest::appendVLQ(pattern, 180);
            MidiTest::append(pattern, {0xFF, 0x2F, 0x00});
            const Bytes file = MidiTest::smf(2, 96, {emptyPattern, pattern});
            Midi::MidiFile midi;
            const auto loaded = MidiTest::loadBytes(midi, file);
            MidiTest::check(counters, loaded.loaded && !loaded.threw && midi.fileFormat() == 2,
                            "a format 2 file with an empty pattern and trailing silence loads");
            endTicksAre(midi, {120, 480}, "format 2 patterns keep independent ending ticks");
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters, saved.saved && saved.bytes == byteString(file),
                            "format 2 patterns save their exact ending ticks");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            const int track = midi.createTrack();
            midi.createNoteOnEvent(track, 0, 0, 60, 64);
            midi.createNoteOffEvent(track, 480, 0, 60, 64);
            MidiTest::check(counters, midi.trackEndTick(track) == 480,
                            "a new track without a requested ending tick defaults to its last event");
            const auto defaultSaved = MidiTest::saveStream(midi);
            const Bytes defaultBody = MidiTest::bytes({0x00, 0x90, 0x3C, 0x40, 0x83, 0x60, 0x80, 0x3C, 0x40,
                                                        0x00, 0xFF, 0x2F, 0x00});
            const Bytes defaultFile = MidiTest::smf(0, 480, {defaultBody});
            MidiTest::check(counters, defaultSaved.saved && defaultSaved.bytes == byteString(defaultFile),
                            "a new track without a requested ending tick keeps the zero-delta EOT output");
            MidiTest::check(counters, midi.setTrackEndTick(track, 960) && midi.trackEndTick(track) == 960,
                            "setTrackEndTick extends an existing track beyond its last event");
            auto *late = midi.createNoteOnEvent(track, 1200, 1, 62, 64);
            MidiTest::check(counters, late != nullptr && midi.trackEndTick(track) == 1200,
                            "an event beyond the requested ending tick determines the effective end");
            const auto withLate = MidiTest::saveStream(midi);
            Midi::MidiFile lateReloaded;
            const auto lateRoundTrip = withLate.saved ? MidiTest::loadStream(lateReloaded, withLate.bytes)
                                                      : MidiTest::LoadOutcome{};
            MidiTest::check(counters, lateRoundTrip.loaded && lateReloaded.trackEndTick(track) == 1200,
                            "saving after the requested end is overtaken places EOT after the later event");
            midi.removeEvent(late);
            delete late;
            MidiTest::check(counters, midi.trackEndTick(track) == 960,
                            "removing a late event reveals the retained requested ending tick");
            const auto afterRemoval = MidiTest::saveStream(midi);
            Midi::MidiFile removalReloaded;
            const auto removalRoundTrip = afterRemoval.saved
                ? MidiTest::loadStream(removalReloaded, afterRemoval.bytes)
                : MidiTest::LoadOutcome{};
            MidiTest::check(counters,
                            removalRoundTrip.loaded && removalReloaded.trackEndTick(track) == 960 &&
                                removalReloaded.events().size() == 2,
                            "saving after removing the late event restores the requested trailing silence");
            const bool invalidRejected =
                !midi.setTrackEndTick(99, 1440) && !midi.setTrackEndTick(track, -1) &&
                midi.trackEndTick(track) == 960 && midi.trackEndTick(99) == 0;
            MidiTest::check(counters, invalidRejected,
                            "setTrackEndTick rejects unknown tracks and negative ticks without changing state");
            MidiTest::check(counters, midi.setTrackEndTick(track, 240) && midi.trackEndTick(track) == 480,
                            "a requested ending tick earlier than the last event is reported as the last event");
            const auto earlier = MidiTest::saveStream(midi);
            Midi::MidiFile earlierReloaded;
            const auto earlierRoundTrip = earlier.saved ? MidiTest::loadStream(earlierReloaded, earlier.bytes)
                                                        : MidiTest::LoadOutcome{};
            MidiTest::check(counters, earlierRoundTrip.loaded && earlierReloaded.trackEndTick(track) == 480,
                            "a requested ending tick before the last event does not move EOT before that event");
        }
        {
            constexpr uint32_t kMaxDelta = 0x0FFFFFFFU;
            constexpr int32_t kMaxTrailingEnd = 0x1FFFFFFE;
            Bytes body;
            MidiTest::appendVLQ(body, kMaxDelta);
            MidiTest::append(body, {0x90, 0x3C, 0x40});
            MidiTest::appendVLQ(body, kMaxDelta);
            MidiTest::append(body, {0xFF, 0x2F, 0x00});
            const Bytes file = MidiTest::smf(0, 480, {body});
            Midi::MidiFile midi;
            const auto loaded = MidiTest::loadBytes(midi, file);
            MidiTest::check(counters,
                            loaded.loaded && !loaded.threw && midi.trackEndTick(0) == kMaxTrailingEnd,
                            "the maximum four-byte final EOT delta survives loading as an absolute tick");
            const auto saved = MidiTest::saveStream(midi);
            MidiTest::check(counters, saved.saved && saved.bytes == byteString(file),
                            "the maximum four-byte final EOT delta is written back unchanged");
            Midi::MidiFile reloaded;
            const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes)
                                                : MidiTest::LoadOutcome{};
            MidiTest::check(counters, roundTrip.loaded && reloaded.trackEndTick(0) == kMaxTrailingEnd,
                            "the maximum four-byte trailing silence survives save and reload");
        }
        {
            Midi::MidiFile boundary;
            boundary.setFileFormat(0);
            boundary.setResolution(480);
            boundary.createTrack();
            boundary.createNoteOnEvent(0, 0, 0, 60, 64);
            MidiTest::check(counters, boundary.setTrackEndTick(0, 0x0FFFFFFF),
                            "setTrackEndTick accepts the largest single-VLQ ending offset");
            const auto saved = MidiTest::saveStream(boundary);
            Midi::MidiFile reloaded;
            const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes)
                                                : MidiTest::LoadOutcome{};
            MidiTest::check(counters, roundTrip.loaded && reloaded.trackEndTick(0) == 0x0FFFFFFF,
                            "a requested ending offset at the 28-bit VLQ limit saves and reloads");

            Midi::MidiFile tooFar;
            tooFar.setFileFormat(0);
            tooFar.setResolution(480);
            tooFar.createTrack();
            tooFar.createNoteOnEvent(0, 0, 0, 60, 64);
            const bool accepted = tooFar.setTrackEndTick(0, 0x10000000);
            const auto rejected = MidiTest::saveStream(tooFar);
            MidiTest::check(counters,
                            accepted && tooFar.trackEndTick(0) == 0x10000000 && !rejected.saved &&
                                !rejected.threw && rejected.bytes.empty(),
                            "a requested ending offset above the 28-bit VLQ limit fails stream serialization");

            TempDirectory temp;
            const std::filesystem::path destination = temp.path / "existing.mid";
            const std::string sentinel = "keep existing bytes";
            {
                std::ofstream out(destination, std::ios::binary | std::ios::trunc);
                out.write(sentinel.data(), static_cast<std::streamsize>(sentinel.size()));
            }
            const bool pathSaved = tooFar.save(destination);
            const std::string after = byteString(MidiTest::readFile(destination));
            MidiTest::check(counters, !pathSaved && after == sentinel && std::filesystem::is_regular_file(destination),
                            "an unencodable requested ending tick leaves an existing destination untouched");
        }
        {
            Midi::MidiFile source;
            source.setFileFormat(0);
            source.setResolution(480);
            const int track = source.createTrack();
            source.createNoteOnEvent(track, 0, 0, 60, 64);
            source.createNoteOffEvent(track, 480, 0, 60, 64);
            MidiTest::check(counters, source.setTrackEndTick(track, 960), "setup: source has a requested ending tick");
            Midi::MidiFile moved(std::move(source));
            MidiTest::check(counters,
                            moved.trackEndTick(track) == 960 && source.trackEndTick(track) == 0 &&
                                source.tracks().empty(),
                            "move construction transfers requested ending ticks and leaves the source empty");
            Midi::MidiFile target;
            target.setResolution(480);
            target.createTrack();
            target.createNoteOnEvent(0, 0, 0, 50, 64);
            target.setTrackEndTick(0, 120);
            target = std::move(moved);
            MidiTest::check(counters,
                            target.trackEndTick(track) == 960 && moved.trackEndTick(track) == 0 &&
                                moved.tracks().empty(),
                            "move assignment replaces ending ticks and leaves the source empty");
            moved.setResolution(480);
            const int reusedInMoved = moved.createTrack();
            moved.setTrackEndTick(reusedInMoved, 240);
            const auto reusedSaved = MidiTest::saveStream(moved);
            Midi::MidiFile reusedReloaded;
            const auto reusedRoundTrip = reusedSaved.saved
                ? MidiTest::loadStream(reusedReloaded, reusedSaved.bytes)
                : MidiTest::LoadOutcome{};
            MidiTest::check(counters,
                            reusedInMoved == 0 && reusedRoundTrip.loaded &&
                                reusedReloaded.trackEndTick(reusedInMoved) == 240,
                            "a moved-from MidiFile can store a new requested ending tick");
            target.clear();
            MidiTest::check(counters, target.trackEndTick(track) == 0 && target.tracks().empty(),
                            "clear removes requested ending ticks");
            target.setResolution(480);
            const int freshTrack = target.createTrack();
            MidiTest::check(counters, target.trackEndTick(freshTrack) == 0,
                            "a track created after clear starts without a requested ending tick");
        }
        {
            Midi::MidiFile midi;
            midi.setFileFormat(1);
            midi.setResolution(480);
            const int first = midi.createTrack();
            const int second = midi.createTrack();
            midi.createNoteOnEvent(first, 0, 0, 60, 64);
            midi.createNoteOnEvent(second, 240, 1, 62, 64);
            midi.setTrackEndTick(first, 960);
            midi.setTrackEndTick(second, 480);
            midi.removeTrack(second);
            MidiTest::check(counters,
                            midi.trackEndTick(second) == 0 && midi.trackEndTick(first) == 960 &&
                                midi.tracks().size() == 1,
                            "removeTrack clears only the removed track's ending tick");
            const int reused = midi.createTrack();
            MidiTest::check(counters, reused == second && midi.trackEndTick(reused) == 0,
                            "a reused track identifier does not inherit the removed track's ending tick");
            const auto saved = MidiTest::saveStream(midi);
            Midi::MidiFile reloaded;
            const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes)
                                                : MidiTest::LoadOutcome{};
            MidiTest::check(counters, roundTrip.loaded, "the file after removing and recreating a track reloads");
            endTicksAre(reloaded, {960, 0}, "removing and recreating a track preserves the other ending tick");
        }
        {
            Midi::MidiFile midi;
            midi.setResolution(480);
            midi.createTrack();
            auto *stray = new Midi::MidiEvent();
            stray->setType(Midi::MidiEvent::NoteOn);
            stray->setTrack(99);
            stray->setVoice(0);
            stray->setNote(60);
            stray->setVelocity(64);
            midi.addEvent(240, stray);
            MidiTest::check(counters, midi.trackEndTick(99) == 0,
                            "trackEndTick reports zero for an unregistered track even when an event carries its id");
        }
        {
            Midi::MidiFile midi;
            const auto loaded = MidiTest::loadBytes(midi, issueFile);
            const auto bad = MidiTest::loadStream(midi, "not a midi file");
            MidiTest::check(counters,
                            loaded.loaded && !bad.loaded && !bad.threw && midi.tracks().empty() &&
                                midi.trackEndTick(0) == 0,
                            "a failed load clears previously loaded ending ticks");
            midi.setResolution(480);
            const int track = midi.createTrack();
            MidiTest::check(counters, track == 0 && midi.trackEndTick(track) == 0,
                            "a track created after a failed load has no stale ending tick");
        }
        {
            Midi::MidiFile source;
            source.setFileFormat(0);
            source.setResolution(480);
            const int track = source.createTrack();
            source.createTempoEvent(track, 0, 120.0f);
            source.createNote(track, 0, 480, 0, 60, 100, 64);
            source.createNote(track, 0, 240, 1, 62, 100, 64);
            Midi::MidiFile *split = source.oneTrackPerVoice();
            MidiTest::check(counters, split != nullptr, "oneTrackPerVoice accepts a format 0 source");
            if (split != nullptr) {
                endTicksAre(*split, {0, 480, 240},
                            "oneTrackPerVoice without a requested source end keeps per-track defaults");
                const auto saved = MidiTest::saveStream(*split);
                Midi::MidiFile reloaded;
                const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes)
                                                    : MidiTest::LoadOutcome{};
                MidiTest::check(counters, roundTrip.loaded, "the default split file reloads");
                endTicksAre(reloaded, {0, 480, 240},
                            "oneTrackPerVoice without a requested source end preserves old track lengths");
                delete split;
            }
            source.setTrackEndTick(track, 960);
            Midi::MidiFile *ended = source.oneTrackPerVoice();
            MidiTest::check(counters, ended != nullptr, "oneTrackPerVoice accepts a source with an ending tick");
            if (ended != nullptr) {
                endTicksAre(*ended, {960, 960, 960},
                            "oneTrackPerVoice gives every output track the source's effective end");
                const auto saved = MidiTest::saveStream(*ended);
                Midi::MidiFile reloaded;
                const auto roundTrip = saved.saved ? MidiTest::loadStream(reloaded, saved.bytes)
                                                    : MidiTest::LoadOutcome{};
                MidiTest::check(counters, roundTrip.loaded, "the split file with inherited endings reloads");
                endTicksAre(reloaded, {960, 960, 960},
                            "oneTrackPerVoice output tracks save and reload their inherited endings");
                delete ended;
            }
        }
    }

    void testEventFactoryValidation(Counters &counters) {
        std::cout << "=== Event factory validation ===" << std::endl;
        const auto makeFile = []
        {
            Midi::MidiFile midi;
            midi.setFileFormat(0);
            midi.setResolution(480);
            midi.createTrack();
            return midi;
        };
        const auto rejects = [&counters, &makeFile](const char *what, auto &&call)
        {
            auto midi = makeFile();
            auto *result = call(midi);
            MidiTest::check(counters,
                            result == nullptr && midi.events().empty() && midi.tracks().size() == 1,
                            std::string("factory rejects ") + what);
        };
        const auto accepts = [&counters, &makeFile](const char *what, auto &&call)
        {
            auto midi = makeFile();
            auto *result = call(midi);
            MidiTest::check(counters, result != nullptr && midi.events().size() == 1,
                            std::string("factory accepts ") + what);
        };

        rejects("NoteOn voice -1", [](Midi::MidiFile &m) { return m.createNoteOnEvent(0, 0, -1, 60, 100); });
        rejects("NoteOn voice 16", [](Midi::MidiFile &m) { return m.createNoteOnEvent(0, 0, 16, 60, 100); });
        rejects("NoteOn note -1", [](Midi::MidiFile &m) { return m.createNoteOnEvent(0, 0, 0, -1, 100); });
        rejects("NoteOn note 128", [](Midi::MidiFile &m) { return m.createNoteOnEvent(0, 0, 0, 128, 100); });
        rejects("NoteOn velocity -1", [](Midi::MidiFile &m) { return m.createNoteOnEvent(0, 0, 0, 60, -1); });
        rejects("NoteOn velocity 128", [](Midi::MidiFile &m) { return m.createNoteOnEvent(0, 0, 0, 60, 128); });
        rejects("NoteOn negative tick", [](Midi::MidiFile &m) { return m.createNoteOnEvent(0, -1, 0, 60, 100); });
        rejects("NoteOn unknown track", [](Midi::MidiFile &m) { return m.createNoteOnEvent(1, 0, 0, 60, 100); });
        rejects("NoteOff velocity 128", [](Midi::MidiFile &m) { return m.createNoteOffEvent(0, 0, 0, 60, 128); });
        rejects("NoteOff negative tick", [](Midi::MidiFile &m) { return m.createNoteOffEvent(0, -1, 0, 60); });
        rejects("KeyPressure note 128",
                [](Midi::MidiFile &m) { return m.createKeyPressureEvent(0, 0, 0, 128, 64); });
        rejects("KeyPressure amount 128",
                [](Midi::MidiFile &m) { return m.createKeyPressureEvent(0, 0, 0, 60, 128); });
        rejects("ChannelPressure voice 16",
                [](Midi::MidiFile &m) { return m.createChannelPressureEvent(0, 0, 16, 64); });
        rejects("ChannelPressure amount 128",
                [](Midi::MidiFile &m) { return m.createChannelPressureEvent(0, 0, 0, 128); });
        rejects("ControlChange number 128",
                [](Midi::MidiFile &m) { return m.createControlChangeEvent(0, 0, 0, 128, 64); });
        rejects("ControlChange value 128",
                [](Midi::MidiFile &m) { return m.createControlChangeEvent(0, 0, 0, 7, 128); });
        rejects("ProgramChange number 128",
                [](Midi::MidiFile &m) { return m.createProgramChangeEvent(0, 0, 0, 128); });
        rejects("PitchWheel value -1",
                [](Midi::MidiFile &m) { return m.createPitchWheelEvent(0, 0, 0, -1); });
        rejects("PitchWheel value 16384",
                [](Midi::MidiFile &m) { return m.createPitchWheelEvent(0, 0, 0, 16384); });
        rejects("SysEx empty payload", [](Midi::MidiFile &m) { return m.createSysexEvent(0, 0, {}); });
        rejects("SysEx missing F0 or F7 prefix",
                [](Midi::MidiFile &m) { return m.createSysexEvent(0, 0, MidiTest::chars({0x7F, 0x01})); });
        rejects("SysEx negative tick",
                [](Midi::MidiFile &m) { return m.createSysexEvent(0, -1, MidiTest::chars({0xF0})); });
        rejects("Meta number -1",
                [](Midi::MidiFile &m) { return m.createMetaEvent(0, 0, -1, {}); });
        rejects("Meta number 128",
                [](Midi::MidiFile &m) { return m.createMetaEvent(0, 0, 128, {}); });
        rejects("Meta end-of-track type",
                [](Midi::MidiFile &m) { return m.createMetaEvent(0, 0, 0x2F, {}); });
        rejects("Meta negative tick", [](Midi::MidiFile &m) { return m.createMetaEvent(0, -1, 0x01, {}); });
        rejects("Meta unknown track", [](Midi::MidiFile &m) { return m.createMetaEvent(1, 0, 0x01, {}); });
        rejects("Lyric negative tick",
                [](Midi::MidiFile &m) { return m.createLyricEvent(0, -1, MidiTest::chars("la")); });
        rejects("Marker unknown track",
                [](Midi::MidiFile &m) { return m.createMarkerEvent(1, 0, MidiTest::chars("mark")); });
        rejects("Tempo negative tick", [](Midi::MidiFile &m) { return m.createTempoEvent(0, -1, 120.0f); });
        rejects("TimeSignature unknown track", [](Midi::MidiFile &m) { return m.createTimeSignatureEvent(1, 0, 4, 4); });
        rejects("VoiceEvent system status",
                [](Midi::MidiFile &m) { return m.createVoiceEvent(0, 0, packMessage(0xFF, 0, 0)); });
        rejects("VoiceEvent data byte with high bit set",
                [](Midi::MidiFile &m) { return m.createVoiceEvent(0, 0, packMessage(0x90, 60, 0x80)); });
        rejects("VoiceEvent negative tick",
                [](Midi::MidiFile &m) { return m.createVoiceEvent(0, -1, packMessage(0x90, 60, 64)); });
        rejects("createNote invalid start velocity",
                [](Midi::MidiFile &m) { return m.createNote(0, 0, 480, 0, 60, 128, 64); });
        rejects("createNote invalid end velocity",
                [](Midi::MidiFile &m) { return m.createNote(0, 0, 480, 0, 60, 100, 128); });
        rejects("createNote invalid end tick",
                [](Midi::MidiFile &m) { return m.createNote(0, 0, -1, 0, 60, 100, 64); });
        rejects("createNote end before start",
                [](Midi::MidiFile &m) { return m.createNote(0, 480, 0, 0, 60, 100, 64); });

        {
            auto midi = makeFile();
            auto *existing = midi.createNoteOnEvent(0, 0, 0, 60, 100);
            auto *rejected = midi.createNoteOffEvent(0, 480, 0, 60, 128);
            auto *note = midi.createNote(0, 0, 480, 0, 60, 128, 64);
            auto *voice = midi.createVoiceEvent(0, 0, 0);
            const auto events = midi.events();
            MidiTest::check(counters,
                            existing != nullptr && rejected == nullptr && note == nullptr && voice == nullptr &&
                                events.size() == 1 && events.front() == existing,
                            "rejected factories leave existing events untouched and createNote inserts no partial note");
        }
        {
            auto midi = makeFile();
            auto *start = midi.createNote(0, 0, 480, 0, 60, 100, 64);
            const auto events = midi.events();
            const bool ordered = events.size() == 2 &&
                events.front()->type() == Midi::MidiEvent::NoteOn && events.front()->tick() == 0 &&
                events.back()->type() == Midi::MidiEvent::NoteOff && events.back()->tick() == 480;
            MidiTest::check(counters,
                            start != nullptr && ordered && events.front() == start &&
                                start->type() == Midi::MidiEvent::NoteOn && start->tick() == 0,
                            "valid createNote inserts note-on before note-off and returns the note-on event");
        }
        {
            auto midi = makeFile();
            auto *start = midi.createNote(0, 240, 240, 0, 60, 100, 64);
            const auto events = midi.events();
            const bool ordered = events.size() == 2 &&
                events.front()->type() == Midi::MidiEvent::NoteOn && events.front()->tick() == 240 &&
                events.back()->type() == Midi::MidiEvent::NoteOff && events.back()->tick() == 240;
            MidiTest::check(counters, start != nullptr && ordered && events.front() == start,
                            "same-tick createNote keeps note-on before note-off");
        }

        accepts("NoteOn minimum fields",
                [](Midi::MidiFile &m) { return m.createNoteOnEvent(0, 0, 0, 0, 0); });
        accepts("NoteOn maximum fields",
                [](Midi::MidiFile &m) { return m.createNoteOnEvent(0, 0, 15, 127, 127); });
        accepts("NoteOff maximum fields",
                [](Midi::MidiFile &m) { return m.createNoteOffEvent(0, 0, 15, 127, 127); });
        accepts("KeyPressure maximum fields",
                [](Midi::MidiFile &m) { return m.createKeyPressureEvent(0, 0, 15, 127, 127); });
        accepts("ChannelPressure maximum fields",
                [](Midi::MidiFile &m) { return m.createChannelPressureEvent(0, 0, 15, 127); });
        accepts("ControlChange maximum fields",
                [](Midi::MidiFile &m) { return m.createControlChangeEvent(0, 0, 15, 127, 127); });
        accepts("ProgramChange maximum fields",
                [](Midi::MidiFile &m) { return m.createProgramChangeEvent(0, 0, 15, 127); });
        accepts("PitchWheel minimum value",
                [](Midi::MidiFile &m) { return m.createPitchWheelEvent(0, 0, 0, 0); });
        accepts("PitchWheel maximum value",
                [](Midi::MidiFile &m) { return m.createPitchWheelEvent(0, 0, 15, 16383); });
        accepts("SysEx F0-only payload",
                [](Midi::MidiFile &m) { return m.createSysexEvent(0, 0, MidiTest::chars({0xF0})); });
        accepts("SysEx F7 escape payload",
                [](Midi::MidiFile &m) { return m.createSysexEvent(0, 0, MidiTest::chars({0xF7, 0x01, 0x02})); });
        accepts("Meta empty payload",
                [](Midi::MidiFile &m) { return m.createMetaEvent(0, 0, 0x7F, {}); });
        accepts("Lyric empty payload",
                [](Midi::MidiFile &m) { return m.createLyricEvent(0, 0, {}); });
        accepts("Marker empty payload", [](Midi::MidiFile &m) { return m.createMarkerEvent(0, 0, {}); });
        accepts("Tempo boundary fields", [](Midi::MidiFile &m) { return m.createTempoEvent(0, 0, 120.0f); });
        accepts("TimeSignature boundary fields",
                [](Midi::MidiFile &m) { return m.createTimeSignatureEvent(0, 0, 255, 128); });
        accepts("VoiceEvent valid channel message",
                [](Midi::MidiFile &m) { return m.createVoiceEvent(0, 0, packMessage(0xEF, 0x7F, 0x7F)); });
    }
} // namespace

    void runSyntheticTests(MidiTest::Counters &counters) {
    testMessagePacking(counters);
    testTempoAndTimeSignatureCreation(counters);
    testFileHeadersAndChunks(counters);
    testChannelEventsAndRunningStatus(counters);
    testSysExMetaAndVLQ(counters);
    testMalformedInputs(counters);
    testContainerBoundsAndMutationRobustness(counters);
    testStreamStateAndFileSafety(counters);
        testTimeConversion(counters);
        testEventManagement(counters);
        testTrackEndTicks(counters);
        testEventFactoryValidation(counters);
}
