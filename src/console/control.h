#pragma once
#include "scenes.h"
#include "library.h"

namespace x32 {
// UI-independent control boundary used by remote protocols and their test hosts.
struct ConsoleStatus {
    bool ethernetConnected = false, powered = false, ready = false;
    int selected = 0, page = 0, tab = 0; // Stable section-local tab ID used on the wire.
    bool locked = false, muteGroups = false, utility = false, geqOnFaders = false;
};
class ConsoleControl {
public:
    virtual ~ConsoleControl() = default;
    virtual ConsoleStatus remoteStatus() const = 0;
    virtual ConsoleSetup& consoleSetup() = 0;
    virtual void select(int strip, Mixer&, bool followSolo = true) = 0;
    virtual const Show& scenes() const = 0;
    virtual int sceneSelection() const = 0;
    virtual void selectScene(int row) = 0;
    virtual bool goScene(int row, Mixer&) = 0;
    virtual void rememberSceneMix(int row, const Mixer&) = 0;
    virtual bool undoScene(int stepsBack, Mixer&) = 0;
    virtual void storeScene(int row, std::string name, std::string notes, const Mixer&) = 0;
    virtual bool renameScene(int row, std::string name, std::string notes) = 0;
    virtual bool copyScene(int from, int to) = 0;
    virtual bool deleteScene(int row) = 0;
    virtual bool setShowMask(int field, int value) = 0;
    virtual void setShowName(std::string name) = 0;
    virtual void setSceneSafes(int row, int mask) = 0;
    virtual void setCue(int row,Cue) = 0;
    virtual void setSnippet(int row,Snippet) = 0;
    virtual bool loadSnippet(int row,Mixer&) = 0;
    virtual unsigned sceneRevision() const = 0;
    virtual const PresetLibrary& library() const = 0;
    virtual unsigned libraryRevision() const = 0;
};
} // namespace x32
