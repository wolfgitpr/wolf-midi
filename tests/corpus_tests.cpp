#include "test_suites.h"
#include "test_support.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    struct ManifestRow {
        std::string file;
        long long bytes = 0;
        long long format = 0;
        long long ppq = 0;
        long long tracks = 0;
        long long events = 0;
        MidiTest::EventCounts counts;
    };

    std::vector<std::string> splitTabs(const std::string &line) {
        std::vector<std::string> fields;
        std::stringstream stream(line);
        std::string field;
        while (std::getline(stream, field, '\t')) {
            if (!field.empty() && field.back() == '\r') {
                field.pop_back();
            }
            fields.push_back(field);
        }
        return fields;
    }

    bool readManifest(const std::filesystem::path &path, std::vector<ManifestRow> &rows, std::string &error) {
        std::ifstream file(path);
        if (!file) {
            error = "cannot open manifest " + path.string();
            return false;
        }
        std::string line;
        if (!std::getline(file, line)) {
            error = "manifest is empty";
            return false;
        }
        const std::string expectedHeader =
            "file\tbytes\tformat\tppq\ttracks\tevents\tnotes_on\tnotes_off\tkey_pressure\tchannel_pressure\t"
            "control_change\tprogram_change\tpitch_wheel\tsysex\tmeta\ttempo\ttime_signature\ttrack_name\t"
            "lyrics\tmarker\tmax_tick";
        const std::vector<std::string> header = splitTabs(line);
        const std::vector<std::string> expectedFields = splitTabs(expectedHeader);
        if (header != expectedFields) {
            error = "manifest header does not match the expected columns";
            return false;
        }
        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.empty()) {
                continue;
            }
            const auto fields = splitTabs(line);
            if (fields.size() != expectedFields.size()) {
                error = "malformed manifest row: " + line;
                return false;
            }
            try {
                ManifestRow row;
                row.file = fields[0];
                row.bytes = std::stoll(fields[1]);
                row.format = std::stoll(fields[2]);
                row.ppq = std::stoll(fields[3]);
                row.tracks = std::stoll(fields[4]);
                row.events = std::stoll(fields[5]);
                row.counts.notesOn = std::stoll(fields[6]);
                row.counts.notesOff = std::stoll(fields[7]);
                row.counts.keyPressure = std::stoll(fields[8]);
                row.counts.channelPressure = std::stoll(fields[9]);
                row.counts.controlChanges = std::stoll(fields[10]);
                row.counts.programChanges = std::stoll(fields[11]);
                row.counts.pitchWheels = std::stoll(fields[12]);
                row.counts.sysex = std::stoll(fields[13]);
                row.counts.meta = std::stoll(fields[14]);
                row.counts.tempo = std::stoll(fields[15]);
                row.counts.timeSignatures = std::stoll(fields[16]);
                row.counts.trackNames = std::stoll(fields[17]);
                row.counts.lyrics = std::stoll(fields[18]);
                row.counts.markers = std::stoll(fields[19]);
                row.counts.maxTick = std::stoll(fields[20]);
                rows.push_back(std::move(row));
            }
            catch (const std::exception &exception) {
                error = std::string("invalid manifest number: ") + exception.what();
                return false;
            }
        }
        if (rows.empty()) {
            error = "manifest contains no fixtures";
            return false;
        }
        std::set<std::string> names;
        for (const auto &row : rows) {
            if (!names.insert(row.file).second) {
                error = "manifest contains duplicate fixture " + row.file;
                return false;
            }
        }
        return true;
    }

    bool hasMeta(const Midi::MidiFile &file, const int track, const int number, const std::vector<char> &data) {
        const auto events = file.eventsForTrack(track);
        return std::any_of(
            events.begin(), events.end(), [&](const Midi::MidiEvent *event)
            { return event->type() == Midi::MidiEvent::Meta && event->number() == number && event->data() == data; });
    }

    bool hasEventText(const Midi::MidiFile &file, const Midi::MidiEvent::EventType type, const int number,
                      const std::string &text) {
        const auto events = file.events();
        for (const auto *event : events) {
            if (event->type() == type && event->number() == number && event->data() == MidiTest::chars(text)) {
                return true;
            }
        }
        return false;
    }

    void checkChannelEventInvariants(MidiTest::Counters &counters, const Midi::MidiFile &file,
                                     const std::string &fileLabel) {
        bool fieldsValid = true;
        bool tracksValid = true;
        bool ticksValid = true;
        int32_t previousTick = 0;
        std::vector<int> trackIds;
        const auto trackList = file.tracks();
        trackIds.assign(trackList.begin(), trackList.end());
        const auto events = file.events();
        for (const auto *event : events) {
            if (event->tick() < previousTick) {
                ticksValid = false;
            }
            previousTick = event->tick();
            if (std::find(trackIds.begin(), trackIds.end(), event->track()) == trackIds.end()) {
                tracksValid = false;
            }
            switch (event->type()) {
            case Midi::MidiEvent::NoteOn:
            case Midi::MidiEvent::NoteOff:
                fieldsValid = fieldsValid && event->voice() >= 0 && event->voice() <= 15 && event->note() >= 0 &&
                    event->note() <= 127 && event->velocity() >= 0 && event->velocity() <= 127;
                break;
            case Midi::MidiEvent::KeyPressure:
                fieldsValid = fieldsValid && event->voice() >= 0 && event->voice() <= 15 && event->note() >= 0 &&
                    event->note() <= 127 && event->amount() >= 0 && event->amount() <= 127;
                break;
            case Midi::MidiEvent::ChannelPressure:
                fieldsValid = fieldsValid && event->voice() >= 0 && event->voice() <= 15 && event->amount() >= 0 &&
                    event->amount() <= 127;
                break;
            case Midi::MidiEvent::ControlChange:
                fieldsValid = fieldsValid && event->voice() >= 0 && event->voice() <= 15 && event->number() >= 0 &&
                    event->number() <= 127 && event->value() >= 0 && event->value() <= 127;
                break;
            case Midi::MidiEvent::ProgramChange:
                fieldsValid = fieldsValid && event->voice() >= 0 && event->voice() <= 15 && event->number() >= 0 &&
                    event->number() <= 127;
                break;
            case Midi::MidiEvent::PitchWheel:
                fieldsValid = fieldsValid && event->voice() >= 0 && event->voice() <= 15 && event->value() >= 0 &&
                    event->value() <= 16383;
                break;
            case Midi::MidiEvent::Meta:
                fieldsValid = fieldsValid && event->number() >= 0 && event->number() <= 127;
                break;
            case Midi::MidiEvent::SysEx:
                fieldsValid = fieldsValid && !event->data().empty();
                break;
            default:
                fieldsValid = false;
                break;
            }
        }
        MidiTest::check(counters, fieldsValid, fileLabel + ": all parsed channel, meta, and sysex fields are in range");
        MidiTest::check(counters, tracksValid, fileLabel + ": every event belongs to a declared track");
        MidiTest::check(counters, ticksValid, fileLabel + ": events are sorted by nondecreasing tick");
    }

    void checkOneCorpusFile(MidiTest::Counters &counters, const std::filesystem::path &directory,
                            const ManifestRow &row) {
        const std::filesystem::path path = directory / row.file;
        const std::string label = row.file;

        MidiTest::check(counters, std::filesystem::is_regular_file(path), label + ": fixture exists");
        if (!std::filesystem::is_regular_file(path)) {
            return;
        }
        MidiTest::checkEqual(counters, static_cast<long long>(std::filesystem::file_size(path)), row.bytes,
                             label + ": fixture byte size matches manifest");

        Midi::MidiFile midi;
        const MidiTest::LoadOutcome load = [&]
        {
            try {
                MidiTest::LoadOutcome outcome;
                outcome.loaded = midi.load(path);
                return outcome;
            }
            catch (const std::exception &exception) {
                MidiTest::LoadOutcome outcome;
                outcome.threw = true;
                outcome.error = exception.what();
                return outcome;
            }
            catch (...) {
                MidiTest::LoadOutcome outcome;
                outcome.threw = true;
                outcome.error = "unknown exception";
                return outcome;
            }
        }();
        MidiTest::check(counters, !load.threw,
                        label + ": path load does not throw" + (load.threw ? " (" + load.error + ")" : ""));
        MidiTest::check(counters, load.loaded, label + ": public-domain MIDI loads successfully");
        if (!load.loaded) {
            return;
        }

        MidiTest::checkEqual(counters, midi.fileFormat(), row.format,
                             label + ": SMF format matches independent fingerprint");
        MidiTest::checkEqual(counters, midi.divisionType() == Midi::MidiFile::PPQ ? midi.resolution() : -1, row.ppq,
                             label + ": PPQ resolution matches independent fingerprint");
        MidiTest::checkEqual(counters, static_cast<long long>(midi.tracks().size()), row.tracks,
                             label + ": track count matches independent fingerprint");
        const auto events = midi.events();
        MidiTest::checkEqual(counters, static_cast<long long>(events.size()), row.events,
                             label + ": stored event count matches independent fingerprint");
        const MidiTest::EventCounts counts = MidiTest::countEvents(midi);
        MidiTest::checkEqual(counters, counts.notesOn, row.counts.notesOn, label + ": NoteOn count");
        MidiTest::checkEqual(counters, counts.notesOff, row.counts.notesOff, label + ": NoteOff count");
        MidiTest::checkEqual(counters, counts.keyPressure, row.counts.keyPressure, label + ": KeyPressure count");
        MidiTest::checkEqual(counters, counts.channelPressure, row.counts.channelPressure,
                             label + ": ChannelPressure count");
        MidiTest::checkEqual(counters, counts.controlChanges, row.counts.controlChanges,
                             label + ": ControlChange count");
        MidiTest::checkEqual(counters, counts.programChanges, row.counts.programChanges,
                             label + ": ProgramChange count");
        MidiTest::checkEqual(counters, counts.pitchWheels, row.counts.pitchWheels, label + ": PitchWheel count");
        MidiTest::checkEqual(counters, counts.sysex, row.counts.sysex, label + ": SysEx count");
        MidiTest::checkEqual(counters, counts.meta, row.counts.meta, label + ": non-EOT Meta count");
        MidiTest::checkEqual(counters, counts.tempo, row.counts.tempo, label + ": tempo count");
        MidiTest::checkEqual(counters, counts.timeSignatures, row.counts.timeSignatures,
                             label + ": time signature count");
        MidiTest::checkEqual(counters, counts.trackNames, row.counts.trackNames, label + ": track name count");
        MidiTest::checkEqual(counters, counts.lyrics, row.counts.lyrics, label + ": lyric count");
        MidiTest::checkEqual(counters, counts.markers, row.counts.markers, label + ": marker count");
        MidiTest::checkEqual(counters, counts.maxTick, row.counts.maxTick,
                             label + ": maximum tick matches independent fingerprint");
        checkChannelEventInvariants(counters, midi, label);

        const MidiTest::SaveOutcome saved = MidiTest::saveStream(midi);
        MidiTest::check(counters, !saved.threw && saved.saved,
                        label + ": saved back to stream without error" + (saved.threw ? " (" + saved.error + ")" : ""));
        MidiTest::check(counters, saved.bytes.size() >= 14 && saved.bytes.compare(0, 4, "MThd") == 0,
                        label + ": serialized output starts with an SMF header");
        if (!saved.saved) {
            return;
        }
        Midi::MidiFile reloaded;
        const MidiTest::LoadOutcome roundTrip = MidiTest::loadStream(reloaded, saved.bytes);
        MidiTest::check(counters, !roundTrip.threw && roundTrip.loaded,
                        label + ": serialized output reloads without error" +
                            (roundTrip.threw ? " (" + roundTrip.error + ")" : ""));
        if (!roundTrip.loaded) {
            return;
        }
        const auto expected = MidiTest::snapshot(midi);
        const auto actual = MidiTest::snapshot(reloaded);
        const bool same = expected == actual;
        MidiTest::check(counters, same,
                        label + ": save and reload preserves the complete event list" +
                            (same ? "" : " (" + MidiTest::describeDifference(expected, actual) + ")"));
        MidiTest::checkEqual(counters, reloaded.fileFormat(), midi.fileFormat(),
                             label + ": rebuilt file keeps its format");
        MidiTest::checkEqual(counters, reloaded.resolution(), midi.resolution(),
                             label + ": rebuilt file keeps its resolution");
        MidiTest::checkEqual(counters, static_cast<long long>(reloaded.tracks().size()),
                             static_cast<long long>(midi.tracks().size()),
                             label + ": rebuilt file keeps its track count");
        bool endingTicksPreserved = true;
        for (const int track : midi.tracks()) {
            if (reloaded.trackEndTick(track) != midi.trackEndTick(track)) {
                endingTicksPreserved = false;
            }
        }
        MidiTest::check(counters, endingTicksPreserved,
                        label + ": save and reload preserves every track ending tick");
    }
} // namespace

void runCorpusTests(MidiTest::Counters &counters) {
    std::cout << "=== Public-domain MIDI corpus ===" << std::endl;
    const std::filesystem::path directory = MidiTest::dataDirectory() / "public-domain-midi";
    std::vector<ManifestRow> rows;
    std::string error;
    const bool manifestOk = readManifest(directory / "manifest.tsv", rows, error);
    MidiTest::check(counters, manifestOk,
                    "public-domain MIDI manifest loads" + (manifestOk ? std::string() : " (" + error + ")"));
    MidiTest::checkEqual(counters, static_cast<long long>(rows.size()), 19,
                         "public-domain MIDI manifest lists the curated fixtures");
    if (!manifestOk) {
        return;
    }

    for (const auto &row : rows) {
        checkOneCorpusFile(counters, directory / "midi", row);
    }

    // Expected semantic values come from an independent raw SMF scan and, where accepted, mido.
    {
        Midi::MidiFile midi;
        const auto outcome = [&]
        {
            MidiTest::LoadOutcome result;
            try {
                result.loaded = midi.load(directory / "midi" / "tinsagu-nu-hana.mid");
            }
            catch (...) {
                result.threw = true;
            }
            return result;
        }();
        MidiTest::check(counters, outcome.loaded && !outcome.threw, "tinsagu-nu-hana: format 0 PPQ 960 fixture loads");
        if (outcome.loaded) {
            int minPitch = 20000;
            int maxPitch = -1;
            const auto events = midi.events();
            for (const auto *event : events) {
                if (event->type() == Midi::MidiEvent::PitchWheel) {
                    minPitch = std::min(minPitch, event->value());
                    maxPitch = std::max(maxPitch, event->value());
                }
            }
            MidiTest::checkEqual(counters, minPitch, 128, "tinsagu-nu-hana: minimum 14-bit PitchWheel value");
            MidiTest::checkEqual(counters, maxPitch, 12288, "tinsagu-nu-hana: maximum 14-bit PitchWheel value");
            MidiTest::check(counters, midi.tracks().size() == 1 && midi.fileFormat() == 0 && midi.resolution() == 960,
                            "tinsagu-nu-hana: format, PPQ, and single-track header preserved");
        }
    }
    {
        Midi::MidiFile midi;
        const bool loaded = midi.load(directory / "midi" / "bertini-etude-32-10.mid");
        MidiTest::check(counters, loaded, "bertini-etude-32-10: format 0 fixture loads");
        if (loaded) {
            MidiTest::check(counters, hasMeta(midi, 0, 0x54, MidiTest::chars({0x21, 0x00, 0x00, 0x00, 0x00})),
                            "bertini-etude-32-10: SMPTE offset meta payload is preserved verbatim");
        }
    }
    {
        Midi::MidiFile midi;
        const bool loaded = midi.load(directory / "midi" / "marseillaise.mid");
        MidiTest::check(counters, loaded, "marseillaise: corpus fixture loads");
        if (loaded) {
            MidiTest::check(counters,
                            hasMeta(midi, 0, Midi::MidiEvent::TimeSignature, MidiTest::chars({0x00, 0x02, 0x30, 0x08})),
                            "marseillaise: zero-numerator time signature bytes are preserved without interpretation");
            MidiTest::check(counters, hasMeta(midi, 1, 0x08, MidiTest::chars("Bright Yamaha Grand")),
                            "marseillaise: program name meta 0x08 payload is preserved");
            MidiTest::check(counters, hasMeta(midi, 1, 0x09, MidiTest::chars("SF2: Fluid R3 GM")),
                            "marseillaise: device name meta 0x09 payload is preserved");
        }
    }
    {
        Midi::MidiFile midi;
        const bool loaded = midi.load(directory / "midi" / "el-salvador-anthem.mid");
        MidiTest::check(counters, loaded,
                        "el-salvador-anthem: real-world fixture with unusual SMPTE offset meta loads");
        if (loaded) {
            MidiTest::check(counters, hasMeta(midi, 0, 0x54, MidiTest::chars({0x80, 0x00, 0x00, 0x00, 0x00})),
                            "el-salvador-anthem: SMPTE offset payload with non-standard frame-rate bits is preserved");
            MidiTest::check(counters, midi.fileFormat() == 1 && midi.resolution() == 480 && midi.tracks().size() == 12,
                            "el-salvador-anthem: header matches raw fingerprint");
        }
    }
    {
        Midi::MidiFile midi;
        const bool loaded = midi.load(directory / "midi" / "praeger-adagio-religioso.mid");
        MidiTest::check(counters, loaded, "praeger-adagio-religioso: multi-tempo fixture loads");
        if (loaded) {
            bool foundFirstTempo = false;
            const auto events = midi.eventsForTrack(0);
            for (const auto *event : events) {
                if (event->type() == Midi::MidiEvent::Meta && event->number() == Midi::MidiEvent::Tempo &&
                    event->tick() == 0) {
                    foundFirstTempo = event->data() == MidiTest::chars({0x10, 0xF4, 0x47});
                    break;
                }
            }
            MidiTest::check(counters, foundFirstTempo,
                            "praeger-adagio-religioso: first tempo event is 0x10F447 at tick 0");
            const auto all = midi.eventsForTrack(0);
            const auto firstTimeSignature = std::find_if(all.begin(), all.end(),
                                                         [](const Midi::MidiEvent *event)
                                                         {
                                                             return event->type() == Midi::MidiEvent::Meta &&
                                                                 event->number() == Midi::MidiEvent::TimeSignature;
                                                         });
            MidiTest::check(counters,
                            firstTimeSignature != all.end() &&
                                (*firstTimeSignature)->data() == MidiTest::chars({1, 2, 24, 8}),
                            "praeger-adagio-religioso: opening 1/4 time signature is decoded to raw meta bytes");
        }
    }
    {
        Midi::MidiFile midi;
        const bool loaded = midi.load(directory / "midi" / "rathgeber-14-18.mid");
        MidiTest::check(counters, loaded, "rathgeber-14-18: lyrics and pitch-wheel fixture loads");
        if (loaded) {
            int minPitch = 20000;
            int maxPitch = -1;
            bool firstLyricFound = false;
            const auto events = midi.events();
            for (const auto *event : events) {
                if (event->type() == Midi::MidiEvent::PitchWheel) {
                    minPitch = std::min(minPitch, event->value());
                    maxPitch = std::max(maxPitch, event->value());
                }
                if (!firstLyricFound && event->type() == Midi::MidiEvent::Meta &&
                    event->number() == Midi::MidiEvent::Lyric) {
                    firstLyricFound = event->data() == MidiTest::chars("Lau");
                }
            }
            MidiTest::checkEqual(counters, minPitch, 7429, "rathgeber-14-18: minimum decoded PitchWheel value");
            MidiTest::checkEqual(counters, maxPitch, 8330, "rathgeber-14-18: maximum decoded PitchWheel value");
            MidiTest::check(counters, firstLyricFound, "rathgeber-14-18: first lyric text is preserved");
        }
    }
    {
        Midi::MidiFile midi;
        const bool loaded = midi.load(directory / "midi" / "mutopia-459-1.mid");
        MidiTest::check(counters, loaded, "mutopia-459-1: vocal lyric fixture loads");
        if (loaded) {
            MidiTest::check(counters, hasEventText(midi, Midi::MidiEvent::Meta, Midi::MidiEvent::Lyric, "Hal"),
                            "mutopia-459-1: lyric text is preserved");
        }
    }
}
