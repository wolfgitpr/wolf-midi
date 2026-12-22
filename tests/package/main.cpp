#include <wolf-midi/MidiFile.h>

#include <ios>
#include <sstream>

int main() {
    Midi::MidiFile source;
    source.setFileFormat(0);
    source.setResolution(480);
    const int track = source.createTrack();
    if (source.createNote(track, 0, 480, 0, 60, 100, 64) == nullptr) {
        return 1;
    }

    std::ostringstream encoded(std::ios::out | std::ios::binary);
    if (!source.save(encoded)) {
        return 2;
    }

    Midi::MidiFile loaded;
    std::istringstream input(encoded.str(), std::ios::in | std::ios::binary);
    if (!loaded.load(input)) {
        return 3;
    }

    const auto events = loaded.events();
    if (events.size() != 2 || loaded.tracks().size() != 1 || loaded.fileFormat() != 0 ||
        loaded.resolution() != 480) {
        return 4;
    }
    bool sawNoteOn = false;
    bool sawNoteOff = false;
    for (const auto *event : events) {
        sawNoteOn = sawNoteOn || event->type() == Midi::MidiEvent::NoteOn;
        sawNoteOff = sawNoteOff || event->type() == Midi::MidiEvent::NoteOff;
    }
    return sawNoteOn && sawNoteOff ? 0 : 5;
}
