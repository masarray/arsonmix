// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PresetState.h"
#include <juce_core/juce_core.h>

namespace rappson {
// Non-real-time storage; no paths derived from user-provided strings.
// TemporaryFile keeps the previous valid file if writing/replacement fails.
class PresetFiles final {
public:
    explicit PresetFiles(juce::File root):directory(std::move(root)){}
    bool loadSession(Snapshot& s) const {return load(directory.getChildFile("session.rappson"),s);}
    bool saveSession(const Snapshot& s) const {return save(directory.getChildFile("session.rappson"),s);}
    bool loadUser(unsigned i,Snapshot& s) const {return i<4&&load(userFile(i),s);}
    bool saveUser(unsigned i,const Snapshot& s) const {return i<4&&save(userFile(i),s);}
private:
    juce::File userFile(unsigned i) const {return directory.getChildFile("user-"+juce::String(i+1)+".rappson");}
    static bool load(const juce::File& f,Snapshot& s){
        if(!f.existsAsFile()||f.getSize()<=0||f.getSize()>16384)return false;
        juce::MemoryBlock bytes;
        if(!f.loadFileAsData(bytes)||bytes.getSize()>16384)return false;
        return decodeSnapshot(std::string_view(static_cast<const char*>(bytes.getData()),bytes.getSize()),s);
    }
    bool save(const juce::File& f,const Snapshot& s) const {
        const auto text=encodeSnapshot(s);
        if(text.empty()||directory.createDirectory().failed())return false;
        juce::TemporaryFile temp(f);
        if(!temp.getFile().replaceWithData(text.data(),text.size()))return false;
        return temp.overwriteTargetFileWithTemporary();
    }
    juce::File directory;
};
}
