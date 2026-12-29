#pragma once
#include "draw.hpp"
namespace qf {
class SongWatcher {
    struct Signal;
    std::shared_ptr<Signal> signal;
    std::jthread reader;
public:
    explicit SongWatcher(int player,unsigned short servicePort=9863);
    void suspend(bool paused);
    NowPlaying current();
};
int musicClient(wstring app);
NowPlaying windowMetadata(int player,wstring title);
#ifdef QF_TEST
NowPlaying testServiceSong(unsigned short port);
NowPlaying testWindowSong(DWORD pid,int source,unsigned paused=0);
#endif
struct PetChoice { HWND window;DWORD pid;wstring label; };
vector<PetChoice> petChoices();
bool validPet(HWND window,DWORD pid);
wstring padName(int vk);
wstring padLabel(const Decorations&,int index);
struct KeyPulses {
    std::array<Tick,padKeys> until{};
    unsigned update(unsigned pressed,Tick at,int hold);
};
struct WidgetPainter {
    std::unique_ptr<Canvas> canvas;
    std::shared_ptr<const Image> paint(int w,int h,const std::function<void(Canvas&)>&);
    std::shared_ptr<const Image> song(const NowPlaying&);
    std::shared_ptr<const Image> pad(const Decorations&,unsigned down,bool builtin,bool blink=false,
                                     float left=-1,float right=-1);
};
Box widgetBox(Dims out,const WidgetFrame& tile);
Box widgetBox(Dims out,Dims pixels,int corner,int size,int offset);
int cameraClearance(const Options&,int corner);
struct RecordingWidgets {
    const Options& o;
    State& state;
    WidgetPainter painter;
    std::unique_ptr<SongWatcher> watcher;
    KeyPulses keys;
    Tick sampleTime{-sec};
    unsigned pressed{},previous{~0u};
    bool wasBuiltin{},blinked{};
    NowPlaying now;
    std::array<WidgetFrame,2> tiles{};
    RecordingWidgets(const Options&,State&);
    ~RecordingWidgets();
    void pause(bool paused);
    void sample(const Target&,Tick at);
    void frame(Tick at,MusicTrack* deferred);
};
struct WidgetMonitor {
    struct Layer {
        HWND window{};
        std::shared_ptr<const Image> displayed;
        RECT area{};
        void show(const WidgetFrame&,RECT);
        void hide();
        ~Layer();
    };
    std::array<Layer,2> layers;
    void update(const Target&,WidgetFeed&);
    void hide();
};
struct SongArt {
    WidgetPainter painter;
    NowPlaying previous;
    std::shared_ptr<const Image> cached;
    WidgetFrame tile(const NowPlaying&,int corner,int size,int offset);
};
} // namespace qf
