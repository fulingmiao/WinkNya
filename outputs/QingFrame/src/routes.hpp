#pragma once
#include "base.hpp"

namespace qf {
struct SoundProgram {
    AppSource source;
    wstring name;
    bool active{};
    vector<DWORD> parents; // Checked against process creation times for this snapshot only.
};
bool overlaps(const SoundProgram&,const SoundProgram&);
bool processAudioSupported();
vector<SoundProgram> soundPrograms();
wstring sourceName(const AppSource&);
wstring soundModeLabel(AudioMode);
wstring processName(DWORD pid);
vector<DWORD> activeAudioPids();
AppSource audioIdentity(DWORD pid);
// A PID selected in this session has priority. Only a unique process at
// the original absolute path can be picked again after an app restart.
vector<AppSource> resolvePrograms(const AudioRoutes&, const vector<SoundProgram>&);
}
