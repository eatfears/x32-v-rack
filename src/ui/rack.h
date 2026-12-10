#pragma once
#include "rack_layout.h"
#include "lcd/home.h"
#include "audio/audio_load.h"
#include "console/scenes.h"
#include "console/control.h"
#include "console/library.h"
#include "panel_bitmap.h"
#include <chrono>
#ifdef _WIN32
#include <future>
#endif
#include <memory>
#include <optional>
#include <string>

class Rack : private rackart::PanelView, public x32::ConsoleControl {
public:
    Rack();
    bool load();
    x32::ConsoleStatus remoteStatus() const override {
        return {ethernetCable, poweredOn(), ready(), displayStrip, page, lcd::section(profile, page).tabs[tab].id,
                locked(), muteGroupsOpen, utilityOpen(), geqOnFaders};
    }
    bool poweredOn() const { return acConnected && powerSwitchOn; }
    bool ready() const { return powerPhase == PowerPhase::running; }
    void beginBoot();
    bool advancePower(ULONGLONG now);
    ULONGLONG usbAccessUntil = 0;
    bool usbCable = false, showAudioCables = true;
    bool ethernetPlugged() const { return ethernetCable; }
    void setEthernetCable(bool plugged);
    bool remoteConnected = false;
    bool usbDriveAt(int x, int y) const;
    void screen(Gdiplus::Graphics&, const x32::Mixer&, const x32::Connections&, const SYSTEMTIME&);
    void paint(HWND window, const x32::Mixer& mixer, const x32::Connections& connections,
               HDC target = nullptr);
    void prepareCenterPlate(HWND window);
    rackart::PanelMode mode = rackart::PanelMode::front;
    bool resizing = false;
    bool zoomedToBody() const { return bodyZoom; }
    bool zoomedToCenter() const { return centerZoom; }
    void leaveCenter() { centerZoom = false; centerAmount = centerFrom = 0.f; }
    const rackart::PanelView& view() const { return *this; }
    x32::ConsoleSetup& consoleSetup() override { return setup; }
    void restoreView(const rackart::PanelView&, const x32::Mixer&);
    void setLcdProfile(lcd::Profile, const x32::Mixer&);
    int socketAt(int x, int y) const;
    bool point(HWND window, POINT pixel, int &x, int &y) const;
    bool interactive(int x, int y) const;
    std::wstring tooltip(int x, int y, const x32::Mixer&) const;
    void talkShortcut(bool down, x32::Mixer&);
    bool draggingKnob() const { return knobGesture == KnobGesture::turning; }
    bool press(int x, int y, x32::Mixer &mixer);
    void turn(int x, int y, int steps, x32::Mixer &mixer);
    bool move(int x, int y, x32::Mixer &mixer);
    struct ReleaseAction {
        int openSocket = -1, unplugInput = -1;
        bool saveBeforeShutdown = false;
    };
    ReleaseAction release(int x, int y, x32::Mixer &mixer);
    void cancel(x32::Mixer &mixer);
    bool animateControls(ULONGLONG now);
    void home();
    void openUsbRecorder(x32::Mixer&);
    void syncSource(const x32::Mixer &mixer);
    void previewStrip(int strip);
    void select(int strip, x32::Mixer&, bool followSolo = true) override;
    int panelStrip = 0, displayStrip = 0;
    x32::MeterLevels meters{};
    x32::Spectrum spectrum;
    x32::AudioLoadReading audioLoad{};
    std::array<std::wstring, 4> audioBuffers{};
    static RECT audioLoadBounds(HWND window);
    bool onMeters() const { return page == rackart::metersKey; }
    const x32::Show& scenes() const override { return show; }
    int sceneSelection() const override { return sceneRow; }
    void selectScene(int row) override;
    bool goScene(int row,x32::Mixer&) override;
    void rememberSceneMix(int row,const x32::Mixer&) override;
    bool undoScene(int stepsBack,x32::Mixer&) override;
    void storeScene(int row,std::string name,std::string notes,const x32::Mixer&) override;
    bool renameScene(int row,std::string name,std::string notes) override;
    bool copyScene(int from,int to) override;
    bool deleteScene(int row) override;
    bool setShowMask(int field,int value) override;
    void setShowName(std::string name) override;
    void setSceneSafes(int row,int mask) override;
    void setCue(int row,x32::Cue) override;
    void setSnippet(int row,x32::Snippet) override;
    bool loadSnippet(int row,x32::Mixer&) override;
    bool locked() const { return consoleLocked; }
    bool utilityOpen() const { return channelUtility || libraryOrigin || usbFoldersOpen || routingUtility || sceneUtility; }
    void restartForRateChange(x32::Mixer&);
    unsigned sceneRevision() const override { return showRevision; }
    void restoreShow(x32::Show, bool restoreCurrent);
    enum class SceneFile { none, saveLive, loadScene, saveScene, loadShow, saveShow };
    SceneFile takeSceneFile();
    std::wstring sceneFileName(SceneFile) const;
    void sceneFile(SceneFile, const std::filesystem::path&, const x32::Mixer&);
    void receiveSceneMidi(unsigned message, x32::Mixer&);
    std::array<unsigned,2> takeSceneMidi();
    bool onRta() const { return onMeters() && tab == 4; }
    const x32::PresetLibrary& library() const override { return presets; }
    unsigned libraryRevision() const override { return presetRevision; }
    void restoreLibrary(x32::PresetLibrary bank) { presets=std::move(bank); ++presetRevision; }
    std::filesystem::path presetUsb;
    enum class UsbAction { none, mount, record, stop, play, playSelected, rewind, forward };
    UsbAction usbAction = UsbAction::none;
    bool usbRecording = false, usbPlaying = false, usbPaused = false;
    std::vector<std::filesystem::path> tracks;
    int trackRow = 0;
    std::filesystem::path loadedTrack;
    void refreshTracks();
    std::filesystem::path nextPlaybackTrack() const;
    std::filesystem::path selectedPlaybackTrack() const;
    void recordingFinished(const std::filesystem::path& path);
    unsigned recordSeconds = 0, trackDuration = 0;
    std::wstring recordName;
    std::filesystem::path recordFolder() const { return presetUsb / recordingDirectory; }
    void mountUsb(const std::filesystem::path& folder) {
        presetUsb = folder;
        usbDirectory.clear();
        recordingDirectory.clear();
        browseDirectory.clear();
        tracks.clear();
        usbFoldersOpen = false;
        usbItems.clear();
        pendingImport.reset();
        exportPath.clear();
        usbAccessUntil = 0;
        if (libraryDialog == LibraryDialog::importUsb || libraryDialog == LibraryDialog::importReplace ||
            libraryDialog == LibraryDialog::exportUsb || libraryDialog == LibraryDialog::exportReplace)
            libraryDialog = LibraryDialog::none;
        recordName.clear();
        recordSeconds = trackDuration = 0;
        loadedTrack.clear();
        refreshTracks();
    }
    x32::RtaView rtaView(const x32::Mixer&, bool windowVisible) const;
    int stripDb(int strip) const;
    int rotaryAt(int x, int y) const;
    std::array<rackart::SocketSignal, x32::socketCount> signal{};
    std::array<int, 2> mainDb{-100, -100};

private:
    bool ethernetCable = false;
    void refreshNetworkLink();
    bool centerZoom = false, pressedDisplay = false;
    float centerAmount = 0.f, centerFrom = 0.f;
    ULONGLONG centerChangedAt = 0;
    bool displayAt(int x, int y) const;
    enum class PowerPhase { booting, running, fading, off };
    PowerPhase powerPhase = PowerPhase::running;
    ULONGLONG powerChangedAt = 0;
    float lcdBrightness = 1.f;
    bool fadingBootScreen = false;
    bool powerSwitchOn = true;
    bool acConnected = true, pressedAc = false;
    bool acAt(int x, int y) const;
    void onPowerLost(x32::Mixer&);
    const rackart::Control* controlAt(int x, int y) const;
    bool rearAt(int y) const;
    int earTarget(int x, int y) const;
    int latchAt(int x, int y) const;
    void paintPanel(Gdiplus::Graphics&, Gdiplus::RectF bounds, bool rear,
                    const x32::Mixer&, const x32::Connections&);
    std::unique_ptr<rackart::PanelBitmap> frameBuffer, lcdFrame;
    std::unique_ptr<Gdiplus::Bitmap> materials, stripIcons, rackFrontThumbnail;
    x32::HomePage homePage;
    std::unique_ptr<Gdiplus::Bitmap> behringerLogo, x32RackLogo, xUsbLogo;
    std::unique_ptr<Gdiplus::TextureBrush> grain;
    std::array<std::unique_ptr<rackart::PanelBitmap>, 2> plates;
    std::unique_ptr<rackart::PanelBitmap> centerPlate;
#ifdef _WIN32
    std::future<std::unique_ptr<rackart::PanelBitmap>> pendingCenterPlate;
#endif
    struct ControlImage {
        std::unique_ptr<rackart::PanelBitmap> bitmap;
        std::array<float, 4> state{};
    };
    std::array<ControlImage, std::size(rackart::controls)> controlImages, centerControlImages;
    std::wstring notice;
    x32::PresetLibrary presets=x32::factoryLibrary();
    unsigned presetRevision=0;
    enum class LibraryDialog { none,dpName,load,name,overwrite,erase,importUsb,importReplace,exportUsb,exportReplace,error };
    LibraryDialog libraryDialog=LibraryDialog::none;
    std::wstring libraryMessage;
    std::string presetName;
    int presetCaret=0,presetLetter=0,presetAlphabet=0,usbRow=0,exportRow=0;
    std::filesystem::path usbDirectory,exportPath;
    struct UsbItem { std::filesystem::path name; bool folder; };
    std::vector<UsbItem> usbItems;
    std::shared_ptr<const x32::Preset> pendingImport;
    bool channelUtility = false, usbFoldersOpen = false;
    struct LibraryOrigin { int page, tab, layer, fxSlot; };
    std::optional<LibraryOrigin> libraryOrigin;
    std::optional<x32::Preset> copiedChannel;
    std::filesystem::path recordingDirectory, browseDirectory;
    std::optional<int> usbSourceChoice, usbTapChoice;
    void drawUsb413(lcd::Canvas&,const x32::Mixer&,const wchar_t* elapsed) const;
    int libraryBank() const { return channelUtility ? 0 : tab; }
    int channelScope() const;
    int recordSide = 0;
    void editUsb(int enc, int steps, bool push, x32::Mixer&);
    void drawUsb(lcd::Canvas&, const x32::Mixer&, const wchar_t* elapsed) const;
    void openUsbFolders();
    void editUsbFolders(int enc, int steps, bool push);
    void drawUsbFolders(lcd::Canvas&) const;
    int focusedPreset() const;
    void listPresetUsb();
    void confirmLibrary(bool yes,x32::Mixer&);
    void editLibrary(int enc,int steps,bool push,x32::Mixer&);
    void drawEffectThumbnail(Gdiplus::Graphics&,lcd::Canvas&,const x32::Mixer::Effect&,int x,int y,int w,int h,bool preset=false) const;
    int dpGroup=0, dpLane=0, dpScopeRow=0;
    void drawDp48(lcd::Canvas&,const x32::Mixer&) const;
    void editDp48(int enc,int steps,bool push);
    void drawPresetBank413(Gdiplus::Graphics&,lcd::Canvas&,const x32::Mixer&) const;
    void drawLibraryDialog(lcd::Canvas&) const;
    void drawHomeLibrary413(lcd::Canvas&) const;
    void drawLibrary(Gdiplus::Graphics&,lcd::Canvas&,const x32::Mixer&) const;
    x32::Show show;
    unsigned showRevision = 0;
    int sceneRow = 0, sceneFocus = 0, safeRow = 0, undoRow = 0;
    int cueRow = 0, snippetRow = 0, cueDepth = 0;
    int pendingCueNumber = 0;
    std::array<std::optional<int>,2> cueTargets{};
    std::array<int,4> snippetRows{};
    std::array<int,4> paramRows{};
    std::array<int,6> chanRows{};
    struct RecallUndo { int previous, previousCue, previousSnippet, loaded; x32::SceneMix mix; };
    std::vector<std::unique_ptr<RecallUndo>> sceneUndo;
    std::optional<x32::Scene> copiedScene;
    enum class ScenePrompt { none, go, store, paste, rename, loadScene, loadShow, noUsb, storeSnippet, addCue };
    ScenePrompt scenePrompt = ScenePrompt::none;
    bool sceneUtility = false, importShow = false;
    std::string sceneName;
    std::string sceneNotes;
    bool editingNotes = false;
    int sceneLetter = 0, sceneCaret = 0;
    char sceneCharacter() const;
    SceneFile requestedFile = SceneFile::none;
    std::array<unsigned,2> outgoingMidi{};
    void confirmScene(bool yes, x32::Mixer&);
    void editScenes(int enc,int steps,bool push,x32::Mixer&);
    void drawScenes(lcd::Canvas&) const;
    void editScenes413(int enc,int steps,bool push,x32::Mixer&);
    void drawScenes413(lcd::Canvas&) const;
    void selectCue(int);
    std::vector<int> cueIndexChoices() const;
    void insertNamedCue();
    bool goCue(int,x32::Mixer&);
    void drawMuteGroups413(lcd::Canvas&,const x32::Mixer&) const;
    std::wstring sceneLabel(int row) const;
    std::wstring sceneTitle(int row) const;
    int pressedControl = -1, pressedSocket = -1, pressX = 0, pressY = 0, lastY = 0;
    int pressedEar = -1;
    int pressedLatch = -1;
    enum class KnobGesture { pending, clickCancelled, turning };
    KnobGesture knobGesture = KnobGesture::pending;
    bool holdingTalk = false;
    bool keyHoldingTalk = false;
    bool selectorPending = false;
    struct ControlMotion {
        float angle = 270, depth = 0;
        ULONGLONG releaseAt = 0;
    };
    std::array<ControlMotion, std::size(rackart::controls)> motion{};
    void rotate(int id, int steps, x32::Mixer&);
    std::array<std::optional<int>, 6> routingChoices{};
    std::array<int, 6> routingOriginal{}, routingContext{};
    struct RoutingConversion {
        x32::InputPatch patch;
        decltype(x32::Mixer::userIn) previous, converted;
        bool playback;
    } conversion{};
    int overviewSlot = 0;
    int userInputSlot = 0, userOutputSlot = 0;
    bool routingPlayback = false, routingUtility = false;
    std::optional<int> monitorCandidate;
    int soloOption = 0;
    std::optional<int> oscillatorTypeChoice, oscillatorDestinationChoice;
    void editMonitor(int enc, int steps, bool push, x32::Mixer&);
    int setupPreference = 5, setupLink = 0, preampBlock = 0, networkField = 0, midiOption = 0;
    int setupSnippet = 0, setupStrip = 0, nameCursor = 0, nameChar = 0, nameAlphabet = 0;
    int initTarget = 0, timeField = 0;
    SYSTEMTIME consoleTime() const;
    std::array<std::optional<int>,6> setupChoices{};
    bool consoleLocked = false;
    bool shutdownScreen = false;
    ULONGLONG homePressedAt = 0;
    std::string nameDraft;
    bool editingName = false, confirmingInit = false;
    void enterSetupTab();
    int systemAction = 0, resetAction = 0, audioField = 0, brightnessField = 0;
    int clockField = 0, calendarField = 0, preference413 = 0, link413 = 0;
    int midi413 = 0, bus413 = 0, preampOption = 0, namePreset = 0;
    bool clockEditing = false, calendarEditing = false;
    std::wstring setupMessage;
    void editSetup413(int enc,int steps,bool push,x32::Mixer&);
    void editSetupControl(int pageIndex,int enc,int steps,bool push,x32::Mixer&);
    void drawXUsbCard413(Gdiplus::Graphics&,lcd::Canvas&,int x,int y) const;
    void drawSetup413(Gdiplus::Graphics&,lcd::Canvas&,const x32::Mixer&,const SYSTEMTIME&) const;
    void confirmSetup413(x32::Mixer&);
    void confirmInit(bool yes,x32::Mixer&);
    void editSetup(int enc, int steps, bool push, x32::Mixer&);
    void drawSetup(lcd::Canvas&, const x32::Mixer&, const SYSTEMTIME&) const;
    void drawMonitor(lcd::Canvas&, const x32::Mixer&) const;
    int rtaOption = 0, rtaCandidate = -1, previewRtaOption = 0, automixBank = 0;
    std::array<std::optional<int>, 8> fxCandidates{};
    std::optional<int> fxTypeChoice;
    std::unique_ptr<Gdiplus::Bitmap> fxThumbnails;
    void editEffects(int enc, int steps, bool push, x32::Mixer&);
    bool geqOnFaders=false;
    std::array<int,8> fxBandScroll{};
    void drawEffects413(Gdiplus::Graphics&, lcd::Canvas&, const x32::Mixer&) const;
    void drawEffects(Gdiplus::Graphics&, lcd::Canvas&, const x32::Mixer&) const;
    int outputIndex() const;
    void editRouting(int enc, int steps, bool push, x32::Mixer&);
    void drawRouting413(Gdiplus::Graphics&, lcd::Canvas&, const x32::Mixer&, const x32::Connections&) const;
    void drawRouting(Gdiplus::Graphics&, lcd::Canvas&, const x32::Mixer&, const x32::Connections&) const;
    void click(int id, x32::Mixer&);
    void drawTabs(lcd::Canvas&) const;
    static int mixRows(int strip);
    void editEncoder(int enc, int steps, bool push, x32::Mixer&);
    void control(int id, int steps, bool push, x32::Mixer&);
    void editMeters413(int encoder,int steps,bool push,x32::Mixer&);
    void drawMeters413(lcd::Canvas&, const x32::Mixer&) const;
    void drawMeters(lcd::Canvas&, const x32::Mixer&) const;
    bool setupDialogOpen() const { return page == rackart::setupKey && (editingName || confirmingInit || !setupMessage.empty()); }
    void drawHeader413(lcd::Canvas&, const x32::Mixer&, const SYSTEMTIME&, const wchar_t* elapsed) const;
    void drawPage(Gdiplus::Graphics&, lcd::Canvas&, const x32::Mixer&, const x32::Connections&, const SYSTEMTIME&);
};
