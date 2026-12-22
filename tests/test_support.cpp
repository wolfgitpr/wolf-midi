#include "test_support.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>

namespace MidiTest
{
    void check(Counters &counters, const bool condition, const std::string &what) {
        ++counters.checks;
        if (condition) {
            std::cout << "[  OK  ] " << what << std::endl;
        } else {
            ++counters.failures;
            std::cout << "[ FAIL ] " << what << std::endl;
        }
    }

    void checkEqual(Counters &counters, const long long actual, const long long expected, const std::string &what) {
        const bool equal = actual == expected;
        ++counters.checks;
        if (equal) {
            std::cout << "[  OK  ] " << what << std::endl;
        } else {
            ++counters.failures;
            std::cout << "[ FAIL ] " << what << " (expected " << expected << ", got " << actual << ")" << std::endl;
        }
    }

    std::vector<char> chars(const std::string &text) { return {text.begin(), text.end()}; }

    std::vector<char> chars(const std::initializer_list<int> values) {
        std::vector<char> result;
        result.reserve(values.size());
        for (const int value : values) {
            result.push_back(static_cast<char>(value));
        }
        return result;
    }

    Bytes bytes(const std::initializer_list<int> values) {
        Bytes result;
        result.reserve(values.size());
        for (const int value : values) {
            result.push_back(static_cast<unsigned char>(value));
        }
        return result;
    }

    Bytes readFile(const std::filesystem::path &path) {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    void append(Bytes &target, const std::initializer_list<int> values) {
        target.insert(target.end(), values.begin(), values.end());
    }

    void appendBytes(Bytes &target, const Bytes &values) { target.insert(target.end(), values.begin(), values.end()); }

    void appendU16(Bytes &target, const uint16_t value) {
        target.push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
        target.push_back(static_cast<unsigned char>(value & 0xFF));
    }

    void appendU32(Bytes &target, const uint32_t value) {
        target.push_back(static_cast<unsigned char>((value >> 24) & 0xFF));
        target.push_back(static_cast<unsigned char>((value >> 16) & 0xFF));
        target.push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
        target.push_back(static_cast<unsigned char>(value & 0xFF));
    }

    void appendVLQ(Bytes &target, uint32_t value) {
        unsigned char buffer[4];
        int offset = 3;
        while (true) {
            buffer[offset] = static_cast<unsigned char>(value & 0x7F);
            if (offset < 3) {
                buffer[offset] |= 0x80;
            }
            value >>= 7;
            if (value == 0 || offset == 0) {
                break;
            }
            --offset;
        }
        target.insert(target.end(), buffer + offset, buffer + 4);
    }

    void appendText(Bytes &target, const std::string &text) { target.insert(target.end(), text.begin(), text.end()); }

    Bytes header(const int format, const int trackCount, const int division) {
        Bytes result;
        appendText(result, "MThd");
        appendU32(result, 6);
        appendU16(result, static_cast<uint16_t>(format));
        appendU16(result, static_cast<uint16_t>(trackCount));
        appendU16(result, static_cast<uint16_t>(division));
        return result;
    }

    Bytes trackChunk(const Bytes &body) {
        Bytes result;
        appendText(result, "MTrk");
        appendU32(result, static_cast<uint32_t>(body.size()));
        appendBytes(result, body);
        return result;
    }

    Bytes smf(const int format, const int division, const std::vector<Bytes> &trackBodies) {
        Bytes result = header(format, static_cast<int>(trackBodies.size()), division);
        for (const auto &body : trackBodies) {
            const Bytes chunk = trackChunk(body);
            appendBytes(result, chunk);
        }
        return result;
    }

    Bytes endOfTrack() { return bytes({0x00, 0xFF, 0x2F, 0x00}); }

    std::filesystem::path dataDirectory() {
#ifdef WOLF_MIDI_TEST_DATA_DIR
        return std::filesystem::path(WOLF_MIDI_TEST_DATA_DIR);
#else
        return std::filesystem::path("data");
#endif
    }

    LoadOutcome loadBytes(Midi::MidiFile &file, const Bytes &data) {
        LoadOutcome outcome;
        try {
            std::istringstream in(std::string(data.begin(), data.end()), std::ios::binary | std::ios::in);
            outcome.loaded = file.load(in);
        }
        catch (const std::exception &error) {
            outcome.threw = true;
            outcome.error = error.what();
        }
        catch (...) {
            outcome.threw = true;
            outcome.error = "unknown exception";
        }
        return outcome;
    }

    LoadOutcome loadStream(Midi::MidiFile &file, const std::string &data) {
        LoadOutcome outcome;
        try {
            std::istringstream in(data, std::ios::binary | std::ios::in);
            outcome.loaded = file.load(in);
        }
        catch (const std::exception &error) {
            outcome.threw = true;
            outcome.error = error.what();
        }
        catch (...) {
            outcome.threw = true;
            outcome.error = "unknown exception";
        }
        return outcome;
    }

    SaveOutcome saveStream(Midi::MidiFile &file) {
        SaveOutcome outcome;
        try {
            std::ostringstream out(std::ios::binary | std::ios::out);
            outcome.saved = file.save(out);
            outcome.bytes = out.str();
        }
        catch (const std::exception &error) {
            outcome.threw = true;
            outcome.error = error.what();
        }
        catch (...) {
            outcome.threw = true;
            outcome.error = "unknown exception";
        }
        return outcome;
    }

    bool EventSnapshot::operator==(const EventSnapshot &other) const {
        return type == other.type && tick == other.tick && track == other.track && voice == other.voice &&
            note == other.note && velocity == other.velocity && amount == other.amount && number == other.number &&
            value == other.value && numerator == other.numerator && denominator == other.denominator &&
            data == other.data;
    }

    std::vector<EventSnapshot> snapshot(const Midi::MidiFile &file) {
        std::vector<EventSnapshot> result;
        const auto events = file.events();
        result.reserve(events.size());
        for (const auto *event : events) {
            EventSnapshot item;
            item.type = static_cast<int>(event->type());
            item.tick = event->tick();
            item.track = event->track();
            item.voice = event->voice();
            item.note = event->note();
            item.velocity = event->velocity();
            item.amount = event->amount();
            item.number = event->number();
            item.value = event->value();
            item.numerator = event->numerator();
            item.denominator = event->denominator();
            item.data = event->data();
            result.push_back(std::move(item));
        }
        return result;
    }

    std::string describeDifference(const std::vector<EventSnapshot> &expected,
                                   const std::vector<EventSnapshot> &actual) {
        std::ostringstream out;
        out << "expected " << expected.size() << " events, got " << actual.size() << " events";
        const size_t common = std::min(expected.size(), actual.size());
        for (size_t i = 0; i < common; ++i) {
            if (expected[i] != actual[i]) {
                out << ", first difference at index " << i << " (expected type=" << expected[i].type
                    << " tick=" << expected[i].tick << " track=" << expected[i].track << " voice=" << expected[i].voice
                    << " note=" << expected[i].note << " velocity=" << expected[i].velocity
                    << " value=" << expected[i].value << ", got type=" << actual[i].type << " tick=" << actual[i].tick
                    << " track=" << actual[i].track << " voice=" << actual[i].voice << " note=" << actual[i].note
                    << " velocity=" << actual[i].velocity << " value=" << actual[i].value << ")";
                break;
            }
        }
        return out.str();
    }

    EventCounts countEvents(const Midi::MidiFile &file) {
        EventCounts counts;
        for (const auto *event : file.events()) {
            counts.maxTick = std::max<long long>(counts.maxTick, event->tick());
            switch (event->type()) {
            case Midi::MidiEvent::NoteOn:
                ++counts.notesOn;
                break;
            case Midi::MidiEvent::NoteOff:
                ++counts.notesOff;
                break;
            case Midi::MidiEvent::KeyPressure:
                ++counts.keyPressure;
                break;
            case Midi::MidiEvent::ChannelPressure:
                ++counts.channelPressure;
                break;
            case Midi::MidiEvent::ControlChange:
                ++counts.controlChanges;
                break;
            case Midi::MidiEvent::ProgramChange:
                ++counts.programChanges;
                break;
            case Midi::MidiEvent::PitchWheel:
                ++counts.pitchWheels;
                break;
            case Midi::MidiEvent::SysEx:
                ++counts.sysex;
                break;
            case Midi::MidiEvent::Meta:
                ++counts.meta;
                if (event->number() == Midi::MidiEvent::Tempo) {
                    ++counts.tempo;
                } else if (event->number() == Midi::MidiEvent::TimeSignature) {
                    ++counts.timeSignatures;
                } else if (event->number() == Midi::MidiEvent::TrackName) {
                    ++counts.trackNames;
                } else if (event->number() == Midi::MidiEvent::Lyric) {
                    ++counts.lyrics;
                } else if (event->number() == Midi::MidiEvent::Marker) {
                    ++counts.markers;
                }
                break;
            default:
                break;
            }
        }
        return counts;
    }
} // namespace MidiTest
