/*
 * Copyright 2003-2012 by David G. Slomin
 * Copyright 2012-2015 Augustin Cavalier <waddlesplash>
 * All rights reserved. Distributed under the terms of the MIT license.
 */
#pragma once

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <list>
#include <map>
#include <vector>

#include <wolf-midi/MidiGlobal.h>

namespace Midi
{
    /// Represents one MIDI event. The event owns its optional Meta or SysEx payload.
    class WOLF_MIDI_EXPORT MidiEvent {
    public:
        /// Event kinds stored by MidiFile. Meta and SysEx carry raw payloads; all other kinds are
        /// channel voice messages.
        enum EventType {
            Invalid = -1,
            NoteOn,
            NoteOff,
            KeyPressure,
            ChannelPressure,
            ControlChange,
            ProgramChange,
            PitchWheel,
            Meta,
            SysEx
        };
        /// Standard meta event type numbers. The values match the SMF wire format.
        enum MetaNumbers {
            TrackName = 0x03,
            Tempo = 0x51,
            TimeSignature = 0x58,
            Lyric = 0x5,
            Marker = 0x6
        };

        /// Creates an Invalid event with all fields unset.
        MidiEvent();
        ~MidiEvent();

        /// Returns the event kind.
        inline EventType type() const { return fType; }
        /// Changes the event kind without validating or normalizing other fields.
        inline void setType(const EventType newType) { fType = newType; }

        /// Event time in ticks. Call MidiFile::sort() after editing ticks or tempo meta fields.
        inline int32_t tick() const { return fTick; }
        inline void setTick(const int32_t tick) { fTick = tick; }

        inline int track() const { return fTrackNumber; }
        inline void setTrack(const int trackNumber) { fTrackNumber = trackNumber; }

        inline int voice() const { return fVoice; }
        inline void setVoice(const int voice) { fVoice = voice; }

        inline int note() const { return fNote; }
        inline void setNote(const int note) { fNote = note; }

        inline int velocity() const { return fVelocity; }
        inline void setVelocity(const int velocity) { fVelocity = velocity; }

        inline int amount() const { return fAmount; }
        inline void setAmount(const int amount) { fAmount = amount; }

        inline int number() const { return fNumber; }
        inline void setNumber(const int number) { fNumber = number; }

        inline int value() const { return fValue; }
        inline void setValue(const int value) { fValue = value; }

        /// Returns BPM for a Tempo meta event with a valid nonzero 24-bit payload, otherwise -1.
        float tempo() const;

        /// Cached TimeSignature numerator and denominator, filled when the event is created or loaded
        /// if representable as int. Setters change only the cache and do not rewrite data(), which
        /// is the authoritative payload.
        inline int numerator() const { return fNumerator; }
        inline void setNumerator(const int numerator) { fNumerator = numerator; }

        inline int denominator() const { return fDenominator; }
        inline void setDenominator(const int denominator) { fDenominator = denominator; }

        /// Returns a copy of the raw payload. SysEx data starts with 0xF0 or 0xF7; Meta data
        /// excludes the FF/type/length header.
        inline std::vector<char> data() const { return fData; }
        inline void setData(const std::vector<char> &data) { fData = data; }

        /// Packs a channel voice message in host memory order with the status byte in the lowest
        /// byte. Returns 0 for non-channel events. Fields changed directly through setters are not
        /// validated before packing.
        uint32_t message() const;
        /// Decodes one channel voice message and clears fields from the previous message shape.
        /// Invalid status or data bytes reset the event to Invalid, clear all message fields and
        /// data, and preserve tick and track.
        void setMessage(uint32_t data);

        /// Returns true for NoteOn and NoteOff events.
        inline bool isNoteEvent() const { return ((fType == NoteOn) || (fType == NoteOff)); }

    private:
        int fVoice;
        int fNote;
        int fVelocity;
        int fAmount; ///< KeyPressure or ChannelPressure amount.
        int fNumber; ///< ControlChange or ProgramChange number, or Meta type.
        int fValue; ///< PitchWheel value or ControlChange controller value.
        int fNumerator; ///< Cached TimeSignature numerator.
        int fDenominator; ///< Cached TimeSignature denominator.
        std::vector<char> fData; ///< Raw Meta or SysEx payload.

        int32_t fTick;
        EventType fType;
        int fTrackNumber;
    };

    /// Owns the tracks, events and tempo lookup state of one Standard MIDI File. Copying is
    /// disabled; moving leaves the source empty.
    class WOLF_MIDI_EXPORT MidiFile {
    public:
        /// SMF division values. PPQ is ticks per quarter note; the negative codes identify SMPTE frame rates.
        enum DivisionType {
            Invalid = -1,
            PPQ = 0,
            SMPTE24 = -24,
            SMPTE25 = -25,
            SMPTE30DROP = -29,
            SMPTE30 = -30
        };

        MidiFile();
        ~MidiFile();
        MidiFile(const MidiFile &) = delete;
        MidiFile &operator=(const MidiFile &) = delete;
        MidiFile(MidiFile &&other) noexcept;
        MidiFile &operator=(MidiFile &&other) noexcept;

        /// Deletes all events and tracks and restores the default format 1, PPQ and zero resolution state.
        void clear();
        /// Loads a file, replacing all current state. Returns false without throwing and leaves the
        /// object empty on failure.
        bool load(const std::filesystem::path &filename);
        /// Loads an SMF or RMID stream into memory, replacing all current state. Returns false
        /// without throwing on failure.
        bool load(std::istream &in);
        /// Writes through a sibling temporary and replaces filename on success. Returns false
        /// without altering an existing destination on failure.
        bool save(const std::filesystem::path &filename);
        /// Serializes fully before writing to out. Returns false when the model is not encodable or the stream fails.
        bool save(std::ostream &out);

        /// Converts a format 0 file to a new format 1 file. Track 0 receives meta events except
        /// TrackName, which goes to track 1; other events are grouped by voice on newly allocated
        /// tracks. Returns nullptr for other formats.
        MidiFile *oneTrackPerVoice() const;

        /// Stably sorts events by tick and rebuilds the track-0 tempo index from current event fields.
        void sort();

        /// SMF format written by save: 0, 1 or 2. Format 0 requires exactly one track.
        inline void setFileFormat(const int fileFormat) { fFileFormat = fileFormat; }
        inline int fileFormat() const { return fFileFormat; }

        /// Tick resolution: PPQ in 1..32767, or SMPTE ticks per frame in 1..255. Saving enforces these bounds.
        inline void setResolution(const int resolution) { fResolution = resolution; }
        inline int resolution() const { return fResolution; }

        inline void setDivisionType(const DivisionType type) { fDivType = type; }
        inline DivisionType divisionType() const { return fDivType; }

        /// Inserts e at tick and takes ownership. Ignores nullptr and pointers already owned by this
        /// file, which remain owned by this file. The caller must not pass a pointer owned by
        /// another MidiFile or an already deleted pointer. Event fields are validated by save.
        void addEvent(int32_t tick, MidiEvent *e);
        /// Detaches e without deleting it and leaves ownership with the caller. Unknown or nullptr
        /// pointers are ignored.
        void removeEvent(MidiEvent *e);

        /// Appends a new, unused track identifier and returns it.
        int createTrack();
        /// Removes the track identifier, deletes all events assigned to that track and clears its
        /// requested ending tick.
        void removeTrack(int track);
        /// Stores a requested ending tick for an existing track. The effective end is the later of
        /// this tick and the last event tick. Returns false without changing the file when the
        /// track is unknown or the tick is negative.
        bool setTrackEndTick(int track, int32_t tick);
        /// Returns the effective ending tick: the later of the last event tick and the requested
        /// ending tick. Returns 0 for an unknown track or for an empty track without a requested
        /// ending tick.
        int32_t trackEndTick(int track) const;
        /// Returns a copy of the track identifiers.
        inline std::list<int> tracks() const { return fTracks; }

        /// Event factories return nullptr without changing the file when the track is unknown, the
        /// tick is negative, or a field or payload is invalid. Channel factories require voice in
        /// 0..15 and 7-bit data fields in 0..127; PitchWheel accepts 0..16383.
        MidiEvent *createNoteOnEvent(int track, int32_t tick, int voice, int note, int velocity);
        MidiEvent *createNoteOffEvent(int track, int32_t tick, int voice, int note, int velocity = 64);
        /// NoteOff velocity is the release speed: 127 is fastest and the default is 64.

        MidiEvent *createNote(int track, int32_t start_tick, int32_t end_tick, int voice, int note, int start_velocity,
                              int end_velocity);
        /// Creates NoteOn and NoteOff events and returns the NoteOn event. Rejects end_tick before
        /// start_tick; same-tick notes keep NoteOn before NoteOff.

        MidiEvent *createKeyPressureEvent(int track, int32_t tick, int voice, int note, int amount);
        MidiEvent *createChannelPressureEvent(int track, int32_t tick, int voice, int amount);
        MidiEvent *createControlChangeEvent(int track, int32_t tick, int voice, int number, int value);
        MidiEvent *createProgramChangeEvent(int track, int32_t tick, int voice, int number);
        MidiEvent *createPitchWheelEvent(int track, int32_t tick, int voice, int value);
        /// Stores SysEx data with its leading 0xF0 or 0xF7 byte. Rejects empty or incorrectly
        /// prefixed payloads and payloads above 0x0FFFFFFF following bytes.
        MidiEvent *createSysexEvent(int track, int32_t tick, const std::vector<char> &data);
        /// Stores raw meta payload verbatim. Rejects types outside 0..127, type 0x2F, and payloads
        /// above 0x0FFFFFFF bytes.
        MidiEvent *createMetaEvent(int track, int32_t tick, int number, const std::vector<char> &data);
        /// Tempo is in BPM. Returns nullptr unless finite and 60000000 / tempo, before rounding,
        /// lies in the closed range 1..16777215; the stored 24-bit value is rounded.
        MidiEvent *createTempoEvent(int track, int32_t tick, float tempo);
        /// Returns nullptr unless numerator is in 1..255 and denominator is a positive power of two that fits in int.
        MidiEvent *createTimeSignatureEvent(int track, int32_t tick, int numerator, int denominator);
        MidiEvent *createLyricEvent(int track, int32_t tick, const std::vector<char> &text);
        MidiEvent *createMarkerEvent(int track, int32_t tick, const std::vector<char> &text);
        /// Decodes one channel voice message through setMessage. Invalid message bytes return
        /// nullptr without changing the file.
        MidiEvent *createVoiceEvent(int track, int32_t tick, uint32_t data);

        /// Returns a copy of the owned event pointer list.
        inline std::list<MidiEvent *> events() const { return fEvents; }
        /// Returns borrowed pointers whose voice field equals voice. Meta and SysEx events default to voice -1.
        std::vector<MidiEvent *> events(int voice) const;
        /// Returns borrowed pointers assigned to track.
        std::vector<MidiEvent *> eventsForTrack(int track) const;

        /// Returns time in seconds, or -1.0f for zero/negative resolution or an invalid division
        /// type. PPQ uses the track-0 tempo map starting at 120 BPM. Resolution upper bounds are not checked.
        float timeFromTick(int32_t tick) const;
        /// Returns the tick at a time in seconds, or -1 for zero/negative resolution, invalid
        /// division type, non-finite input or out-of-range result.
        int32_t tickFromTime(float time) const;
        /// Returns beats for tick, or -1.0f for zero/negative resolution or an invalid division type.
        float beatFromTick(int32_t tick) const;
        /// Returns the tick at a beat, or -1 for zero/negative resolution, invalid division type,
        /// non-finite input or out-of-range result.
        int32_t tickFromBeat(float beat) const;

    private:
        /// Returns true when track exists and tick is non-negative.
        bool acceptsNewEvent(int track, int32_t tick) const;
        void addOwnedEvent(int32_t tick, MidiEvent *e);

        std::list<MidiEvent *> fEvents; ///< Owned events in tick order.
        std::list<MidiEvent *> fTempoEvents; ///< Non-owning view of track-0 Tempo events in tick order.
        std::list<int> fTracks;
        std::map<int, int32_t> fTrackEndTicks; ///< Requested ending ticks keyed by track identifier.
        DivisionType fDivType = PPQ;
        int fResolution{};
        int fFileFormat{};

        bool fDisableSort;
    };
} // namespace Midi
