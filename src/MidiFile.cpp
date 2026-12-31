/*
 * Copyright 2003-2012 by David G. Slomin
 * Copyright 2012-2015 Augustin Cavalier <waddlesplash>
 * All rights reserved. Distributed under the terms of the MIT license.
 */
#include <algorithm>
#include <wolf-midi/MidiFile.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <string>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace Midi
{
    namespace
    {
        constexpr std::size_t kMaxPayloadSize = 0x0FFFFFFFULL;

        bool isChannelVoice(const int voice) { return voice >= 0 && voice <= 15; }
        bool isDataByte(const int value) { return value >= 0 && value <= 0x7F; }
        bool isPitchWheelValue(const int value) { return value >= 0 && value <= 0x3FFF; }
    }

    MidiEvent::MidiEvent() {
        fTrackNumber = -1;
        fType = Invalid;
        fVoice = -1;
        fNote = -1;
        fVelocity = -1;
        fAmount = -1;
        fNumber = -1;
        fValue = -1;
        fNumerator = -1;
        fDenominator = -1;
        fData = {};
        fTick = -1;
    }
    MidiEvent::~MidiEvent() = default;

    uint32_t MidiEvent::message() const {
        uint32_t data = 0;
        unsigned char data_as_bytes[4] = {0};

        switch (fType) {
        case NoteOff:
            data_as_bytes[0] = 0x80 | fVoice;
            data_as_bytes[1] = fNote;
            data_as_bytes[2] = fVelocity;
            break;

        case NoteOn:
            data_as_bytes[0] = 0x90 | fVoice;
            data_as_bytes[1] = fNote;
            data_as_bytes[2] = fVelocity;
            break;

        case KeyPressure:
            data_as_bytes[0] = 0xA0 | fVoice;
            data_as_bytes[1] = fNote;
            data_as_bytes[2] = fAmount;
            break;

        case ControlChange:
            data_as_bytes[0] = 0xB0 | fVoice;
            data_as_bytes[1] = fNumber;
            data_as_bytes[2] = fValue;
            break;

        case ProgramChange:
            data_as_bytes[0] = 0xC0 | fVoice;
            data_as_bytes[1] = fNumber;
            break;

        case ChannelPressure:
            data_as_bytes[0] = 0xD0 | fVoice;
            data_as_bytes[1] = fAmount;
            break;

        case PitchWheel:
            data_as_bytes[0] = 0xE0 | fVoice;
            data_as_bytes[1] = fValue & 0x7F;
            data_as_bytes[2] = (fValue >> 7) & 0x7F;
            break;

        default:
            return 0;
        }

        // Preserve the wire byte sequence as a packed value in host memory order.
        std::memcpy(&data, data_as_bytes, sizeof(data));

        return data;
    }


    void MidiEvent::setMessage(const uint32_t data) {
        unsigned char data_as_bytes[4] = {0};
        std::memcpy(data_as_bytes, &data, sizeof(data_as_bytes));

        fType = Invalid;
        fVoice = -1;
        fNote = -1;
        fVelocity = -1;
        fAmount = -1;
        fNumber = -1;
        fValue = -1;
        fNumerator = -1;
        fDenominator = -1;
        fData.clear();

        const unsigned char status = data_as_bytes[0];
        const unsigned char data1 = data_as_bytes[1];
        const unsigned char data2 = data_as_bytes[2];
        const unsigned char kind = status & 0xF0;
        if (kind < 0x80 || kind > 0xE0) {
            return;
        }
        const bool hasSecondDataByte = kind != 0xC0 && kind != 0xD0;
        if (data1 > 0x7F || (hasSecondDataByte && data2 > 0x7F)) {
            return;
        }

        switch (kind) {
        case 0x80: // NoteOff
            setType(NoteOff);
            setVoice(status & 0x0F);
            setNote(data1);
            setVelocity(data2);
            break;

        case 0x90: // NoteOn
            setType(NoteOn);
            setVoice(status & 0x0F);
            setNote(data1);
            setVelocity(data2);
            break;

        case 0xA0: // KeyPressure
            setType(KeyPressure);
            setVoice(status & 0x0F);
            setNote(data1);
            setAmount(data2);
            break;

        case 0xB0: // ControlChange
            setType(ControlChange);
            setVoice(status & 0x0F);
            setNumber(data1);
            setValue(data2);
            break;

        case 0xC0: // ProgramChange
            setType(ProgramChange);
            setVoice(status & 0x0F);
            setNumber(data1);
            break;

        case 0xD0: // ChannelPressure
            setType(ChannelPressure);
            setVoice(status & 0x0F);
            setAmount(data1);
            break;

        case 0xE0: // PitchWheel
            setType(PitchWheel);
            setVoice(status & 0x0F);
            setValue((data2 << 7) | data1);
            break;

        default:
            break;
        }
    }

    float MidiEvent::tempo() const {
        if ((fType != Meta) || (fNumber != Tempo)) {
            return -1;
        }

        if (fData.size() < 3) {
            return -1;
        }

        // Tempo meta payload is a big-endian 24-bit microseconds-per-quarter value.
        unsigned char buffer[3];
        std::memcpy(buffer, fData.data(), 3);

        const int32_t midi_tempo = (buffer[0] << 16) | (buffer[1] << 8) | buffer[2];

        if (midi_tempo <= 0) {
            return -1.0f;
        }

        return static_cast<float>(60000000.0 / midi_tempo);
    }

    MidiFile::MidiFile() : fDisableSort(false) { clear(); }
    MidiFile::~MidiFile() { clear(); }

    MidiFile::MidiFile(MidiFile &&other) noexcept : fDisableSort(false) {
        fEvents.splice(fEvents.end(), other.fEvents);
        fTempoEvents.splice(fTempoEvents.end(), other.fTempoEvents);
        fTracks.splice(fTracks.end(), other.fTracks);
        fTrackEndTicks.swap(other.fTrackEndTicks);
        fDivType = other.fDivType;
        fResolution = other.fResolution;
        fFileFormat = other.fFileFormat;
        fDisableSort = other.fDisableSort;
        other.clear();
    }

    MidiFile &MidiFile::operator=(MidiFile &&other) noexcept {
        if (this == &other) {
            return *this;
        }
        clear();
        fEvents.splice(fEvents.end(), other.fEvents);
        fTempoEvents.splice(fTempoEvents.end(), other.fTempoEvents);
        fTracks.splice(fTracks.end(), other.fTracks);
        fTrackEndTicks.swap(other.fTrackEndTicks);
        fDivType = other.fDivType;
        fResolution = other.fResolution;
        fFileFormat = other.fFileFormat;
        fDisableSort = other.fDisableSort;
        other.clear();
        return *this;
    }

    void MidiFile::clear() {
        for (const auto *e : fEvents)
            delete e;
        fEvents.clear();
        fTempoEvents.clear();
        fTracks.clear();
        fTrackEndTicks.clear();
        fDivType = PPQ;
        fResolution = 0;
        fFileFormat = 1;
        fDisableSort = false;
    }

    bool isGreaterThan(const MidiEvent *e1, const MidiEvent *e2) { return e1->tick() < e2->tick(); }

    MidiFile *MidiFile::oneTrackPerVoice() const {
        if (fFileFormat != 0) {
            return nullptr;
        }

        auto *ret = new MidiFile();

        ret->setDivisionType(fDivType);
        ret->setResolution(fResolution);
        ret->setFileFormat(1);

        std::map<int, int> tracks; // voice -> track
        bool hasRequestedEnd = false;
        int32_t inheritedEnd = 0;
        for (const int track : fTracks) {
            if (fTrackEndTicks.find(track) != fTrackEndTicks.end()) {
                hasRequestedEnd = true;
                inheritedEnd = std::max(inheritedEnd, trackEndTick(track));
            }
        }

        ret->createTrack(); // Track 0
        // Defer ordering until every cloned event has its final track and tick.
        ret->fDisableSort = true;
        bool hasTrackName = false;

        for (const auto *event : fEvents) {
            auto *e = new MidiEvent();
            *e = *event;

            // TrackName joins track 1; other meta events stay on the conductor track.
            if ((e->type() == MidiEvent::Meta) && (e->number() == MidiEvent::TrackName)) {
                e->setTrack(1);
                ret->addOwnedEvent(e->tick(), e);
                hasTrackName = true;
                continue;
            } else if (e->type() == MidiEvent::Meta) {
                e->setTrack(0);
                ret->addOwnedEvent(e->tick(), e);
                continue;
            }

            if (auto it = tracks.find(e->voice()); it == tracks.end()) {
                tracks[e->voice()] = ret->createTrack();
            }

            e->setTrack(tracks[e->voice()]);
            ret->addOwnedEvent(e->tick(), e);
        }

        if (hasTrackName && ret->fTracks.size() == 1) {
            ret->createTrack();
        }
        if (hasRequestedEnd) {
            for (const int track : ret->fTracks) {
                ret->fTrackEndTicks[track] = inheritedEnd;
            }
        }
        ret->fDisableSort = false;
        ret->sort();

        return ret;
    }

    void MidiFile::sort() {
        if (fDisableSort) {
            return;
        }

        // std::list::sort is stable, so equal ticks keep their insertion order.
        fEvents.sort(isGreaterThan);
        // The tempo index is a non-owning view rebuilt from the current event fields.
        fTempoEvents.clear();
        for (auto *event : fEvents) {
            if (event != nullptr && event->track() == 0 && event->type() == MidiEvent::Meta &&
                event->number() == MidiEvent::Tempo) {
                fTempoEvents.push_back(event);
            }
        }
    }

    bool MidiFile::acceptsNewEvent(const int track, const int32_t tick) const {
        return tick >= 0 && std::find(fTracks.begin(), fTracks.end(), track) != fTracks.end();
    }

    void MidiFile::addEvent(const int32_t tick, MidiEvent *e) {
        if (e == nullptr || std::find(fEvents.begin(), fEvents.end(), e) != fEvents.end()) {
            return;
        }
        addOwnedEvent(tick, e);
    }

    void MidiFile::addOwnedEvent(const int32_t tick, MidiEvent *e) {
        e->setTick(tick);
        if (fDisableSort) {
            fEvents.push_back(e);
            if ((e->track() == 0) && (e->type() == MidiEvent::Meta) && (e->number() == MidiEvent::Tempo)) {
                fTempoEvents.push_back(e);
            }
            return;
        }
        auto insertPosition = fEvents.end();
        if (!fEvents.empty() && fEvents.back()->tick() > tick) {
            insertPosition = std::find_if(fEvents.begin(), fEvents.end(),
                                          [tick](const MidiEvent *existing) { return existing->tick() > tick; });
        }
        fEvents.insert(insertPosition, e);

        if ((e->track() == 0) && (e->type() == MidiEvent::Meta) && (e->number() == MidiEvent::Tempo)) {
            auto tempoPosition = fTempoEvents.end();
            if (!fTempoEvents.empty() && fTempoEvents.back()->tick() > tick) {
                tempoPosition = std::find_if(fTempoEvents.begin(), fTempoEvents.end(),
                                             [tick](const MidiEvent *existing) { return existing->tick() > tick; });
            }
            fTempoEvents.insert(tempoPosition, e);
        }
    }

    void MidiFile::removeEvent(MidiEvent *e) {
        if (e == nullptr) {
            return;
        }
        fEvents.remove(e);
        fTempoEvents.remove(e);
    }

    std::vector<MidiEvent *> MidiFile::eventsForTrack(const int track) const {
        std::vector<MidiEvent *> ret;
        for (auto *e : fEvents) {
            if (e->track() == track) {
                ret.push_back(e);
            }
        }
        return ret;
    }

    std::vector<MidiEvent *> MidiFile::events(const int voice) const {
        std::vector<MidiEvent *> ret;
        for (auto *e : fEvents) {
            if (e->voice() == voice) {
                ret.push_back(e);
            }
        }
        return ret;
    }

    int MidiFile::createTrack() {
        int t = 0;
        for (const int existing : fTracks) {
            t = std::max(t, existing + 1);
        }
        fTracks.push_back(t);
        return t;
    }

    void MidiFile::removeTrack(const int track) {
        if (std::find(fTracks.begin(), fTracks.end(), track) == fTracks.end()) {
            return;
        }
        for (auto it = fEvents.begin(); it != fEvents.end();) {
            MidiEvent *event = *it;
            if (event->track() == track) {
                fTempoEvents.remove(event);
                delete event;
                it = fEvents.erase(it);
            } else {
                ++it;
            }
        }
        fTracks.erase(std::find(fTracks.begin(), fTracks.end(), track));
        fTrackEndTicks.erase(track);
    }

    bool MidiFile::setTrackEndTick(const int track, const int32_t tick) {
        if (!acceptsNewEvent(track, tick)) {
            return false;
        }
        fTrackEndTicks[track] = tick;
        return true;
    }

    int32_t MidiFile::trackEndTick(const int track) const {
        if (std::find(fTracks.begin(), fTracks.end(), track) == fTracks.end()) {
            return 0;
        }
        int32_t endTick = 0;
        for (auto it = fEvents.rbegin(); it != fEvents.rend(); ++it) {
            if (const auto *e = *it; e->track() == track) {
                endTick = e->tick();
                break;
            }
        }
        const auto requested = fTrackEndTicks.find(track);
        if (requested != fTrackEndTicks.end() && requested->second > endTick) {
            endTick = requested->second;
        }
        return endTick;
    }

    MidiEvent *MidiFile::createNote(const int track, const int32_t start_tick, const int32_t end_tick, const int voice,
                                    const int note, const int start_velocity, const int end_velocity) {
        if (!acceptsNewEvent(track, start_tick) || !acceptsNewEvent(track, end_tick) ||
            end_tick < start_tick ||
            !isChannelVoice(voice) || !isDataByte(note) || !isDataByte(start_velocity) ||
            !isDataByte(end_velocity)) {
            return nullptr;
        }
        auto *noteOn = createNoteOnEvent(track, start_tick, voice, note, start_velocity);
        if (noteOn == nullptr) {
            return nullptr;
        }
        MidiEvent *noteOff = nullptr;
        try {
            noteOff = createNoteOffEvent(track, end_tick, voice, note, end_velocity);
        } catch (...) {
            removeEvent(noteOn);
            delete noteOn;
            throw;
        }
        if (noteOff == nullptr) {
            removeEvent(noteOn);
            delete noteOn;
            return nullptr;
        }
        return noteOn;
    }

    MidiEvent *MidiFile::createNoteOffEvent(const int track, const int32_t tick, const int voice, const int note,
                                            const int velocity) {
        if (!acceptsNewEvent(track, tick) || !isChannelVoice(voice) || !isDataByte(note) ||
            !isDataByte(velocity)) {
            return nullptr;
        }
        auto *e = new MidiEvent();
        e->setType(MidiEvent::NoteOff);
        e->setTrack(track);
        e->setVoice(voice);
        e->setNote(note);
        e->setVelocity(velocity);
        addOwnedEvent(tick, e);
        return e;
    }

    MidiEvent *MidiFile::createNoteOnEvent(const int track, const int32_t tick, const int voice, const int note,
                                           const int velocity) {
        if (!acceptsNewEvent(track, tick) || !isChannelVoice(voice) || !isDataByte(note) ||
            !isDataByte(velocity)) {
            return nullptr;
        }
        auto *e = new MidiEvent();
        e->setType(MidiEvent::NoteOn);
        e->setTrack(track);
        e->setVoice(voice);
        e->setNote(note);
        e->setVelocity(velocity);
        addOwnedEvent(tick, e);
        return e;
    }

    MidiEvent *MidiFile::createKeyPressureEvent(const int track, const int32_t tick, const int voice, const int note,
                                                const int amount) {
        if (!acceptsNewEvent(track, tick) || !isChannelVoice(voice) || !isDataByte(note) ||
            !isDataByte(amount)) {
            return nullptr;
        }
        auto *e = new MidiEvent();
        e->setType(MidiEvent::KeyPressure);
        e->setTrack(track);
        e->setVoice(voice);
        e->setNote(note);
        e->setAmount(amount);
        addOwnedEvent(tick, e);
        return e;
    }

    MidiEvent *MidiFile::createChannelPressureEvent(const int track, const int32_t tick, const int voice,
                                                    const int amount) {
        if (!acceptsNewEvent(track, tick) || !isChannelVoice(voice) || !isDataByte(amount)) {
            return nullptr;
        }
        auto *e = new MidiEvent();
        e->setType(MidiEvent::ChannelPressure);
        e->setTrack(track);
        e->setVoice(voice);
        e->setAmount(amount);
        addOwnedEvent(tick, e);
        return e;
    }

    MidiEvent *MidiFile::createControlChangeEvent(const int track, const int32_t tick, const int voice,
                                                  const int number, const int value) {
        if (!acceptsNewEvent(track, tick) || !isChannelVoice(voice) || !isDataByte(number) ||
            !isDataByte(value)) {
            return nullptr;
        }
        auto *e = new MidiEvent();
        e->setType(MidiEvent::ControlChange);
        e->setTrack(track);
        e->setVoice(voice);
        e->setNumber(number);
        e->setValue(value);
        addOwnedEvent(tick, e);
        return e;
    }

    MidiEvent *MidiFile::createProgramChangeEvent(const int track, const int32_t tick, const int voice,
                                                  const int number) {
        if (!acceptsNewEvent(track, tick) || !isChannelVoice(voice) || !isDataByte(number)) {
            return nullptr;
        }
        auto *e = new MidiEvent();
        e->setType(MidiEvent::ProgramChange);
        e->setTrack(track);
        e->setVoice(voice);
        e->setNumber(number);
        addOwnedEvent(tick, e);
        return e;
    }

    MidiEvent *MidiFile::createPitchWheelEvent(const int track, const int32_t tick, const int voice, const int value) {
        if (!acceptsNewEvent(track, tick) || !isChannelVoice(voice) || !isPitchWheelValue(value)) {
            return nullptr;
        }
        auto *e = new MidiEvent();
        e->setType(MidiEvent::PitchWheel);
        e->setTrack(track);
        e->setVoice(voice);
        e->setValue(value);
        addOwnedEvent(tick, e);
        return e;
    }

    MidiEvent *MidiFile::createSysexEvent(const int track, const int32_t tick, const std::vector<char> &data) {
        if (!acceptsNewEvent(track, tick) || data.empty() ||
            (static_cast<unsigned char>(data.front()) != 0xF0 &&
             static_cast<unsigned char>(data.front()) != 0xF7) ||
            data.size() - 1 > kMaxPayloadSize) {
            return nullptr;
        }
        auto *e = new MidiEvent();
        e->setType(MidiEvent::SysEx);
        e->setTrack(track);
        e->setData(data);
        addOwnedEvent(tick, e);
        return e;
    }

    MidiEvent *MidiFile::createMetaEvent(const int track, const int32_t tick, const int number,
                                         const std::vector<char> &data) {
        if (!acceptsNewEvent(track, tick) || number < 0 || number > 0x7F || number == 0x2F ||
            data.size() > kMaxPayloadSize) {
            return nullptr;
        }
        auto *e = new MidiEvent();
        e->setType(MidiEvent::Meta);
        e->setTrack(track);
        e->setNumber(number);
        e->setData(data);
        if (number == MidiEvent::TimeSignature && data.size() >= 2) {
            e->setNumerator(static_cast<unsigned char>(data[0]));
            const unsigned int exponent = static_cast<unsigned char>(data[1]);
            if (exponent <= 30) {
                e->setDenominator(1 << exponent);
            }
        }
        addOwnedEvent(tick, e);
        return e;
    }

    MidiEvent *MidiFile::createTempoEvent(const int track, const int32_t tick, const float tempo) {
        if (!std::isfinite(tempo) || tempo <= 0.0f) {
            return nullptr;
        }
        const double microseconds = 60000000.0 / static_cast<double>(tempo);
        if (!std::isfinite(microseconds) || microseconds < 1.0 || microseconds > 16777215.0) {
            return nullptr;
        }
        const auto midi_tempo = static_cast<uint32_t>(std::lround(microseconds));

        // Store the rounded tempo as a big-endian 24-bit integer.
        std::vector<char> buffer(3, 0);
        buffer[0] = static_cast<char>((midi_tempo >> 16) & 0xFF);
        buffer[1] = static_cast<char>((midi_tempo >> 8) & 0xFF);
        buffer[2] = static_cast<char>(midi_tempo & 0xFF);
        return createMetaEvent(track, tick, MidiEvent::Tempo, buffer);
    }

    MidiEvent *MidiFile::createTimeSignatureEvent(const int track, const int32_t tick, const int numerator,
                                                  const int denominator) {
        if (numerator <= 0 || numerator > 255 || denominator <= 0 ||
            (denominator & (denominator - 1)) != 0) {
            return nullptr;
        }
        int exponent = 0;
        for (int value = denominator; value > 1; value >>= 1) {
            ++exponent;
        }
        std::vector<char> buf(4, 0);
        buf[0] = static_cast<char>(numerator);
        buf[1] = static_cast<char>(exponent);
        buf[2] = 24;
        buf[3] = 8;
        return createMetaEvent(track, tick, MidiEvent::TimeSignature, buf);
    }

    MidiEvent *MidiFile::createLyricEvent(const int track, const int32_t tick, const std::vector<char> &text) {
        return createMetaEvent(track, tick, MidiEvent::Lyric, text);
    }

    MidiEvent *MidiFile::createMarkerEvent(const int track, const int32_t tick, const std::vector<char> &text) {
        return createMetaEvent(track, tick, MidiEvent::Marker, text);
    }

    MidiEvent *MidiFile::createVoiceEvent(const int track, const int32_t tick, const uint32_t data) {
        if (!acceptsNewEvent(track, tick)) {
            return nullptr;
        }
        auto *e = new MidiEvent();
        e->setTrack(track);
        e->setMessage(data);
        if (e->type() == MidiEvent::Invalid) {
            delete e;
            return nullptr;
        }
        addOwnedEvent(tick, e);
        return e;
    }

    float MidiFile::timeFromTick(const int32_t tick) const {
        if (fResolution <= 0) {
            return -1.0f;
        }
        switch (fDivType) {
        case PPQ:
            {
                double elapsedSeconds = 0.0;
                int32_t tempo_event_tick = 0;
                double tempo = 120.0;

                for (const auto *e : fTempoEvents) {
                    if (e->tick() >= tick) {
                        break;
                    }
                    if (e->tick() < tempo_event_tick) {
                        continue;
                    }
                    elapsedSeconds += static_cast<double>(e->tick() - tempo_event_tick) * 60.0 /
                                      (static_cast<double>(fResolution) * tempo);
                    tempo_event_tick = e->tick();
                    const float nextTempo = e->tempo();
                    if (nextTempo > 0.0f && std::isfinite(nextTempo)) {
                        tempo = static_cast<double>(nextTempo);
                    }
                }

                elapsedSeconds += static_cast<double>(tick - tempo_event_tick) * 60.0 /
                                  (static_cast<double>(fResolution) * tempo);
                return static_cast<float>(elapsedSeconds);
            }
        case SMPTE24:
            return static_cast<float>(tick) / (static_cast<float>(fResolution) * 24.0f);
        case SMPTE25:
            return static_cast<float>(tick) / (static_cast<float>(fResolution) * 25.0f);
        case SMPTE30DROP:
            return static_cast<float>(tick) / (static_cast<float>(fResolution) * 29.97f);
        case SMPTE30:
            return static_cast<float>(tick) / (static_cast<float>(fResolution) * 30.0f);
        default:
            return -1.0f;
        }
    }

    int32_t MidiFile::tickFromTime(const float time) const {
        switch (fDivType) {
        case PPQ:
            {
                if (fResolution <= 0 || !std::isfinite(time)) {
                    return -1;
                }
                double elapsedSeconds = 0.0;
                int32_t tempo_event_tick = 0;
                double tempo = 120.0;

                for (const auto *e : fTempoEvents) {
                    if (e->tick() < tempo_event_tick) {
                        continue;
                    }
                    const double nextEventSeconds = elapsedSeconds +
                                                    static_cast<double>(e->tick() - tempo_event_tick) * 60.0 /
                                                        (static_cast<double>(fResolution) * tempo);
                    if (nextEventSeconds >= static_cast<double>(time)) {
                        break;
                    }
                    elapsedSeconds = nextEventSeconds;
                    tempo_event_tick = e->tick();
                    const float nextTempo = e->tempo();
                    if (nextTempo > 0.0f && std::isfinite(nextTempo)) {
                        tempo = static_cast<double>(nextTempo);
                    }
                }

                const double remainingSeconds = static_cast<double>(time) - elapsedSeconds;
                const double ticks = static_cast<double>(tempo_event_tick) +
                                     remainingSeconds * static_cast<double>(fResolution) * tempo / 60.0;
                if (!std::isfinite(ticks) || ticks > static_cast<double>(std::numeric_limits<int32_t>::max()) ||
                    ticks < static_cast<double>(std::numeric_limits<int32_t>::min())) {
                    return -1;
                }
                return static_cast<int32_t>(ticks);
            }
        case SMPTE24:
        case SMPTE25:
        case SMPTE30DROP:
        case SMPTE30:
            {
                if (fResolution <= 0 || !std::isfinite(time)) {
                    return -1;
                }
                const double frameRate = fDivType == SMPTE24 ? 24.0
                                        : fDivType == SMPTE25 ? 25.0
                                        : fDivType == SMPTE30DROP ? 29.97
                                        : 30.0;
                const double ticks =
                    static_cast<double>(time) * static_cast<double>(fResolution) * frameRate;
                if (!std::isfinite(ticks) || ticks > std::numeric_limits<int32_t>::max() ||
                    ticks < std::numeric_limits<int32_t>::min()) {
                    return -1;
                }
                return static_cast<int32_t>(ticks);
            }
        default:
            return -1;
        }
    }

    float MidiFile::beatFromTick(const int32_t tick) const {
        if (fResolution <= 0) {
            return -1.0f;
        }
        switch (fDivType) {
        case PPQ:
            return static_cast<float>(tick) / static_cast<float>(fResolution);
        case SMPTE24:
            return static_cast<float>(tick) / 24.0f;
        case SMPTE25:
            return static_cast<float>(tick) / 25.0f;
        case SMPTE30DROP:
            return static_cast<float>(tick) / 29.97f;
        case SMPTE30:
            return static_cast<float>(tick) / 30.0f;
        default:
            return -1.0f;
        }
    }

    int32_t MidiFile::tickFromBeat(const float beat) const {
        if (fResolution <= 0 || !std::isfinite(beat)) {
            return -1;
        }
        switch (fDivType) {
        case PPQ:
        case SMPTE24:
        case SMPTE25:
        case SMPTE30DROP:
        case SMPTE30:
            {
                const double frameRate = fDivType == PPQ ? static_cast<double>(fResolution)
                                        : fDivType == SMPTE24 ? 24.0
                                        : fDivType == SMPTE25 ? 25.0
                                        : fDivType == SMPTE30DROP ? 29.97
                                        : 30.0;
                const double ticks = static_cast<double>(beat) * frameRate;
                if (!std::isfinite(ticks) || ticks > std::numeric_limits<int32_t>::max() ||
                    ticks < std::numeric_limits<int32_t>::min()) {
                    return -1;
                }
                return static_cast<int32_t>(ticks);
            }
        default:
            return -1;
        }
    }

    // Wire-format readers, writers and validation helpers.
    namespace
    {
        bool appendRaw(std::string &out, const void *data, const std::size_t size) {
            if (size == 0) {
                return true;
            }
            if (size > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()) ||
                out.size() > std::numeric_limits<std::size_t>::max() - size) {
                return false;
            }
            out.append(static_cast<const char *>(data), size);
            return true;
        }

        bool appendByte(std::string &out, const unsigned char value) {
            out.push_back(static_cast<char>(value));
            return true;
        }

        bool appendU16(std::string &out, const uint16_t value) {
            const unsigned char bytes[2] = {
                static_cast<unsigned char>((value >> 8) & 0xFF),
                static_cast<unsigned char>(value & 0xFF),
            };
            return appendRaw(out, bytes, sizeof(bytes));
        }

        bool appendU32(std::string &out, const uint32_t value) {
            const unsigned char bytes[4] = {
                static_cast<unsigned char>((value >> 24) & 0xFF),
                static_cast<unsigned char>((value >> 16) & 0xFF),
                static_cast<unsigned char>((value >> 8) & 0xFF),
                static_cast<unsigned char>(value & 0xFF),
            };
            return appendRaw(out, bytes, sizeof(bytes));
        }

        // SMF variable-length quantities carry at most four 7-bit groups.
        bool appendVLQ(std::string &out, const uint32_t value) {
            if (value > 0x0FFFFFFFU) {
                return false;
            }
            unsigned char bytes[4];
            int offset = 3;
            uint32_t remaining = value;
            while (true) {
                bytes[offset] = static_cast<unsigned char>(remaining & 0x7F);
                if (offset < 3) {
                    bytes[offset] |= 0x80;
                }
                remaining >>= 7;
                if (remaining == 0 || offset == 0) {
                    break;
                }
                --offset;
            }
            return appendRaw(out, bytes + offset, static_cast<std::size_t>(4 - offset));
        }

        uint16_t loadU16(const unsigned char *bytes) {
            return static_cast<uint16_t>((static_cast<uint16_t>(bytes[0]) << 8) | bytes[1]);
        }

        uint32_t loadU32(const unsigned char *bytes) {
            return (static_cast<uint32_t>(bytes[0]) << 24) | (static_cast<uint32_t>(bytes[1]) << 16) |
                   (static_cast<uint32_t>(bytes[2]) << 8) | static_cast<uint32_t>(bytes[3]);
        }

        bool readVLQ(const unsigned char *bytes, const std::size_t size, std::size_t &position, uint32_t &value) {
            value = 0;
            for (int index = 0; index < 4; ++index) {
                if (position >= size) {
                    return false;
                }
                const unsigned char byte = bytes[position++];
                value = (value << 7) | (byte & 0x7F);
                if ((byte & 0x80) == 0) {
                    return true;
                }
            }
            return false;
        }

        bool parseTrack(MidiFile &file, const int track, const unsigned char *bytes, const std::size_t size) {
            std::size_t position = 0;
            int64_t absoluteTick = 0;
            unsigned char runningStatus = 0;
            bool ended = false;

            while (position < size) {
                uint32_t delta = 0;
                if (!readVLQ(bytes, size, position, delta)) {
                    return false;
                }
                absoluteTick += delta;
                if (absoluteTick > std::numeric_limits<int32_t>::max() ||
                    absoluteTick < std::numeric_limits<int32_t>::min()) {
                    return false;
                }
                const auto tick = static_cast<int32_t>(absoluteTick);

                if (position >= size) {
                    return false;
                }
                const unsigned char firstByte = bytes[position];
                unsigned char status = 0;
                if ((firstByte & 0x80) == 0) {
                    if (runningStatus == 0) {
                        return false;
                    }
                    status = runningStatus;
                } else {
                    status = firstByte;
                    ++position;
                }

                if (status >= 0x80 && status <= 0xEF) {
                    runningStatus = status;
                    const int voice = status & 0x0F;
                    const unsigned char kind = status & 0xF0;
                    const std::size_t dataBytes = (kind == 0xC0 || kind == 0xD0) ? 1 : 2;
                    if (dataBytes > size - position) {
                        return false;
                    }
                    const unsigned char data1 = bytes[position++];
                    const unsigned char data2 = dataBytes == 2 ? bytes[position++] : 0;
                    if (data1 > 0x7F || (dataBytes == 2 && data2 > 0x7F)) {
                        return false;
                    }
                    switch (kind) {
                    case 0x80:
                        file.createNoteOffEvent(track, tick, voice, data1, data2);
                        break;
                    case 0x90:
                        // Velocity zero is the common compact encoding of NoteOff.
                        if (data2 == 0) {
                            file.createNoteOffEvent(track, tick, voice, data1);
                        } else {
                            file.createNoteOnEvent(track, tick, voice, data1, data2);
                        }
                        break;
                    case 0xA0:
                        file.createKeyPressureEvent(track, tick, voice, data1, data2);
                        break;
                    case 0xB0:
                        file.createControlChangeEvent(track, tick, voice, data1, data2);
                        break;
                    case 0xC0:
                        file.createProgramChangeEvent(track, tick, voice, data1);
                        break;
                    case 0xD0:
                        file.createChannelPressureEvent(track, tick, voice, data1);
                        break;
                    case 0xE0:
                        file.createPitchWheelEvent(track, tick, voice, (static_cast<int>(data2) << 7) | data1);
                        break;
                    default:
                        return false;
                    }
                    continue;
                }

                // Meta and SysEx events cancel running status.
                runningStatus = 0;
                if (status == 0xFF) {
                    if (position >= size) {
                        return false;
                    }
                    const unsigned char number = bytes[position++];
                    if (number > 0x7F) {
                        return false;
                    }
                    uint32_t length = 0;
                    if (!readVLQ(bytes, size, position, length) || length > size - position) {
                        return false;
                    }
                    const unsigned char *payload = bytes + position;
                    position += length;
                    if (number == 0x2F) {
                        if (length != 0) {
                            return false;
                        }
                        file.setTrackEndTick(track, tick);
                        ended = true;
                        break;
                    }
                    std::vector<char> data;
                    if (length != 0) {
                        data.assign(reinterpret_cast<const char *>(payload),
                                    reinterpret_cast<const char *>(payload) + length);
                    }
                    file.createMetaEvent(track, tick, number, data);
                } else if (status == 0xF0 || status == 0xF7) {
                    uint32_t length = 0;
                    if (!readVLQ(bytes, size, position, length) || length > size - position) {
                        return false;
                    }
                    const unsigned char *payload = bytes + position;
                    position += length;
                    std::vector<char> data;
                    data.reserve(static_cast<std::size_t>(length) + 1);
                    data.push_back(static_cast<char>(status));
                    if (length != 0) {
                        data.insert(data.end(), reinterpret_cast<const char *>(payload),
                                    reinterpret_cast<const char *>(payload) + length);
                    }
                    file.createSysexEvent(track, tick, data);
                } else {
                    return false;
                }
            }
            return ended;
        }

        bool parseSmf(MidiFile &file, const unsigned char *bytes, const std::size_t size) {
            if (size < 14 || std::memcmp(bytes, "MThd", 4) != 0) {
                return false;
            }
            const uint32_t headerLength = loadU32(bytes + 4);
            if (headerLength < 6 || headerLength > size - 8) {
                return false;
            }
            const int fileFormat = loadU16(bytes + 8);
            const int trackCount = loadU16(bytes + 10);
            if (fileFormat < 0 || fileFormat > 2) {
                return false;
            }
            if (trackCount == 0 || (fileFormat == 0 && trackCount != 1)) {
                return false;
            }
            const uint16_t division = loadU16(bytes + 12);
            if ((division & 0x8000) != 0) {
                const auto code = static_cast<signed char>((division >> 8) & 0xFF);
                switch (code) {
                case MidiFile::SMPTE24:
                    file.setDivisionType(MidiFile::SMPTE24);
                    break;
                case MidiFile::SMPTE25:
                    file.setDivisionType(MidiFile::SMPTE25);
                    break;
                case MidiFile::SMPTE30DROP:
                    file.setDivisionType(MidiFile::SMPTE30DROP);
                    break;
                case MidiFile::SMPTE30:
                    file.setDivisionType(MidiFile::SMPTE30);
                    break;
                default:
                    return false;
                }
                const int resolution = division & 0xFF;
                if (resolution <= 0) {
                    return false;
                }
                file.setResolution(resolution);
            } else {
                if (division == 0) {
                    return false;
                }
                file.setDivisionType(MidiFile::PPQ);
                file.setResolution(division);
            }
            file.setFileFormat(fileFormat);

            // The header length may be larger than six bytes; chunk scanning starts after it.
            std::size_t position = 8 + headerLength;
            int tracksRead = 0;
            // Non-track chunks before the declared tracks are skipped.
            while (tracksRead < trackCount) {
                if (position + 8 > size) {
                    return false;
                }
                const unsigned char *chunkId = bytes + position;
                const uint32_t chunkSize = loadU32(bytes + position + 4);
                position += 8;
                if (chunkSize > size - position) {
                    return false;
                }
                if (std::memcmp(chunkId, "MTrk", 4) == 0) {
                    if (!parseTrack(file, file.createTrack(), bytes + position, chunkSize)) {
                        return false;
                    }
                    ++tracksRead;
                }
                position += chunkSize;
            }
            return true;
        }

        bool validEventForWrite(const MidiEvent *event) {
            if (event == nullptr) {
                return false;
            }
            const int voice = event->voice();
            switch (event->type()) {
            case MidiEvent::NoteOff:
            case MidiEvent::NoteOn:
                return voice >= 0 && voice <= 15 && event->note() >= 0 && event->note() <= 127 &&
                       event->velocity() >= 0 && event->velocity() <= 127;
            case MidiEvent::KeyPressure:
                return voice >= 0 && voice <= 15 && event->note() >= 0 && event->note() <= 127 &&
                       event->amount() >= 0 && event->amount() <= 127;
            case MidiEvent::ChannelPressure:
                return voice >= 0 && voice <= 15 && event->amount() >= 0 && event->amount() <= 127;
            case MidiEvent::ControlChange:
                return voice >= 0 && voice <= 15 && event->number() >= 0 && event->number() <= 127 &&
                       event->value() >= 0 && event->value() <= 127;
            case MidiEvent::ProgramChange:
                return voice >= 0 && voice <= 15 && event->number() >= 0 && event->number() <= 127;
            case MidiEvent::PitchWheel:
                return voice >= 0 && voice <= 15 && event->value() >= 0 && event->value() <= 16383;
            case MidiEvent::SysEx:
                {
                    const auto data = event->data();
                    return !data.empty() &&
                           (static_cast<unsigned char>(data.front()) == 0xF0 ||
                            static_cast<unsigned char>(data.front()) == 0xF7) &&
                           data.size() - 1 <= 0x0FFFFFFFULL;
                }
            case MidiEvent::Meta:
                // End-of-Track is generated per track by serializeMidi, never stored by the caller.
                return event->number() >= 0 && event->number() <= 0x7F && event->number() != 0x2F &&
                       event->data().size() <= 0x0FFFFFFFULL;
            default:
                return false;
            }
        }

        bool appendEventForWrite(std::string &out, const MidiEvent *event) {
            const int voice = event->voice() & 0x0F;
            switch (event->type()) {
            case MidiEvent::NoteOff:
                return appendByte(out, static_cast<unsigned char>(0x80 | voice)) &&
                       appendByte(out, static_cast<unsigned char>(event->note())) &&
                       appendByte(out, static_cast<unsigned char>(event->velocity()));
            case MidiEvent::NoteOn:
                return appendByte(out, static_cast<unsigned char>(0x90 | voice)) &&
                       appendByte(out, static_cast<unsigned char>(event->note())) &&
                       appendByte(out, static_cast<unsigned char>(event->velocity()));
            case MidiEvent::KeyPressure:
                return appendByte(out, static_cast<unsigned char>(0xA0 | voice)) &&
                       appendByte(out, static_cast<unsigned char>(event->note())) &&
                       appendByte(out, static_cast<unsigned char>(event->amount()));
            case MidiEvent::ControlChange:
                return appendByte(out, static_cast<unsigned char>(0xB0 | voice)) &&
                       appendByte(out, static_cast<unsigned char>(event->number())) &&
                       appendByte(out, static_cast<unsigned char>(event->value()));
            case MidiEvent::ProgramChange:
                return appendByte(out, static_cast<unsigned char>(0xC0 | voice)) &&
                       appendByte(out, static_cast<unsigned char>(event->number()));
            case MidiEvent::ChannelPressure:
                return appendByte(out, static_cast<unsigned char>(0xD0 | voice)) &&
                       appendByte(out, static_cast<unsigned char>(event->amount()));
            case MidiEvent::PitchWheel:
                {
                    const int value = event->value();
                    return appendByte(out, static_cast<unsigned char>(0xE0 | voice)) &&
                           appendByte(out, static_cast<unsigned char>(value & 0x7F)) &&
                           appendByte(out, static_cast<unsigned char>((value >> 7) & 0x7F));
                }
            case MidiEvent::SysEx:
                {
                    const auto data = event->data();
                    if (data.empty()) {
                        return false;
                    }
                    return appendByte(out, static_cast<unsigned char>(data.front())) &&
                           appendVLQ(out, static_cast<uint32_t>(data.size() - 1)) &&
                           appendRaw(out, data.data() + 1, data.size() - 1);
                }
            case MidiEvent::Meta:
                {
                    const auto data = event->data();
                    return appendByte(out, 0xFF) &&
                           appendByte(out, static_cast<unsigned char>(event->number())) &&
                           appendVLQ(out, static_cast<uint32_t>(data.size())) &&
                           appendRaw(out, data.data(), data.size());
                }
            default:
                return false;
            }
        }

        bool serializeMidi(const MidiFile &file, std::string &out) {
            const int fileFormat = file.fileFormat();
            if (fileFormat < 0 || fileFormat > 2) {
                return false;
            }
            const auto trackList = file.tracks();
            if (trackList.empty() || trackList.size() > 0xFFFF) {
                return false;
            }
            if (fileFormat == 0 && trackList.size() != 1) {
                return false;
            }
            std::map<int, std::vector<const MidiEvent *>> byTrack;
            for (const int track : trackList) {
                if (!byTrack.emplace(track, std::vector<const MidiEvent *>()).second) {
                    return false;
                }
            }
            const auto allEvents = file.events();
            for (const auto *event : allEvents) {
                if (event == nullptr) {
                    return false;
                }
                const auto it = byTrack.find(event->track());
                if (it == byTrack.end()) {
                    return false;
                }
                it->second.push_back(event);
            }

            std::string result;
            result.reserve(14);
            if (!appendRaw(result, "MThd", 4) || !appendU32(result, 6) ||
                !appendU16(result, static_cast<uint16_t>(fileFormat)) ||
                !appendU16(result, static_cast<uint16_t>(trackList.size()))) {
                return false;
            }
            if (file.divisionType() == MidiFile::PPQ) {
                if (file.resolution() <= 0 || file.resolution() > 0x7FFF ||
                    !appendU16(result, static_cast<uint16_t>(file.resolution()))) {
                    return false;
                }
            } else {
                const int divisionCode = static_cast<int>(file.divisionType());
                if (divisionCode != MidiFile::SMPTE24 && divisionCode != MidiFile::SMPTE25 &&
                    divisionCode != MidiFile::SMPTE30DROP && divisionCode != MidiFile::SMPTE30) {
                    return false;
                }
                if (file.resolution() <= 0 || file.resolution() > 0xFF ||
                    !appendByte(result, static_cast<unsigned char>(divisionCode & 0xFF)) ||
                    !appendByte(result, static_cast<unsigned char>(file.resolution()))) {
                    return false;
                }
            }

            for (const int track : trackList) {
                const auto &trackEvents = byTrack.at(track);
                std::string body;
                int32_t previousTick = 0;
                for (const auto *event : trackEvents) {
                    if (!validEventForWrite(event)) {
                        return false;
                    }
                    const int32_t tick = event->tick();
                    if (tick < previousTick || tick < 0) {
                        return false;
                    }
                    if (!appendVLQ(body, static_cast<uint32_t>(tick) - static_cast<uint32_t>(previousTick))) {
                        return false;
                    }
                    if (!appendEventForWrite(body, event)) {
                        return false;
                    }
                    previousTick = tick;
                }
                // End the track at the later of its requested end and its last event.
                const int32_t endTick = file.trackEndTick(track);
                if (endTick < previousTick ||
                    !appendVLQ(body, static_cast<uint32_t>(endTick) - static_cast<uint32_t>(previousTick)) ||
                    !appendRaw(body, "\xFF\x2F\x00", 3) ||
                    body.size() > 0xFFFFFFFFULL || !appendRaw(result, "MTrk", 4) ||
                    !appendU32(result, static_cast<uint32_t>(body.size())) || !appendRaw(result, body.data(), body.size())) {
                    return false;
                }
            }
            out = std::move(result);
            return true;
        }
    }

    bool MidiFile::load(const std::filesystem::path &filename) {
        clear();
        if (filename.empty()) {
            return false;
        }
        std::ifstream in(filename, std::ios::binary);
        if (!in.is_open()) {
            return false;
        }
        return load(in);
    }

    bool MidiFile::load(std::istream &in) {
        clear();
        if (!in.good()) {
            return false;
        }
        fDisableSort = true;
        // Parse into this cleared instance; any exception leaves it empty rather than partially populated.
        try {
            const std::string input((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (in.bad()) {
                clear();
                return false;
            }
            const auto *bytes = reinterpret_cast<const unsigned char *>(input.data());
            const std::size_t size = input.size();
            bool parsed = false;
            // RIFF/RMID wraps one SMF payload in a data chunk.
            if (size >= 12 && std::memcmp(bytes, "RIFF", 4) == 0 && std::memcmp(bytes + 8, "RMID", 4) == 0) {
                const uint32_t riffSize = loadU32(bytes + 4);
                if (riffSize < 4) {
                    clear();
                    return false;
                }
                const std::size_t riffEnd =
                    std::min<std::size_t>(size, static_cast<std::size_t>(riffSize) + 8);
                std::size_t position = 12;
                bool foundData = false;
                while (position + 8 <= riffEnd) {
                    const unsigned char *chunkId = bytes + position;
                    const uint32_t chunkSize = loadU32(bytes + position + 4);
                    position += 8;
                    if (chunkSize > riffEnd - position) {
                        clear();
                        return false;
                    }
                    if (std::memcmp(chunkId, "data", 4) == 0) {
                        parsed = parseSmf(*this, bytes + position, chunkSize);
                        foundData = true;
                        break;
                    }
                    position += chunkSize + (chunkSize & 1U);
                }
                if (!foundData) {
                    clear();
                    return false;
                }
            } else {
                parsed = parseSmf(*this, bytes, size);
            }
            if (!parsed) {
                clear();
                return false;
            }
            fDisableSort = false;
            sort();
            return true;
        } catch (...) {
            clear();
            return false;
        }
    }

    bool MidiFile::save(const std::filesystem::path &filename) {
        if (filename.empty()) {
            return false;
        }
        std::string bytes;
        try {
            if (!serializeMidi(*this, bytes)) {
                return false;
            }
        } catch (...) {
            return false;
        }

        // Publish through a sibling temporary so a failed write never truncates the destination.
        static std::atomic<unsigned long long> tempCounter{0};
        const auto serial = tempCounter.fetch_add(1, std::memory_order_relaxed);
#ifdef _WIN32
        const auto processId = static_cast<unsigned long long>(GetCurrentProcessId());
#else
        const auto processId = static_cast<unsigned long long>(getpid());
#endif
        std::filesystem::path temporary;
        try {
            temporary = filename;
            temporary += ".tmp-" + std::to_string(processId) + "-" + std::to_string(serial);
        } catch (...) {
            return false;
        }
        std::error_code error;
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            if (!out.is_open()) {
                return false;
            }
            out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            out.flush();
            if (!out.good()) {
                out.close();
                std::filesystem::remove(temporary, error);
                return false;
            }
            out.close();
            if (out.fail()) {
                std::filesystem::remove(temporary, error);
                return false;
            }
        }

#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(), filename.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            std::filesystem::remove(temporary, error);
            return false;
        }
#else
        std::filesystem::rename(temporary, filename, error);
        if (error) {
            std::filesystem::remove(temporary, error);
            return false;
        }
#endif
        return true;
    }

    bool MidiFile::save(std::ostream &out) {
        std::string bytes;
        try {
            if (!serializeMidi(*this, bytes) ||
                bytes.size() > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max())) {
                return false;
            }
            out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            return static_cast<bool>(out);
        } catch (...) {
            return false;
        }
    }
} // namespace Midi
