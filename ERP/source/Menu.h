#pragma once
#include "Config.h"
#include <Windows.h>
#include <d3d9.h>
#include <filesystem>

namespace ak {
class Effects;class Renderer;
namespace samp {class Client;}
class Menu {
public:
    bool Initialize(IDirect3DDevice9* device);
    void Input();
    void Toggle() {open_=!open_;}
    void Draw(Config& config,const std::filesystem::path& path,Effects& effects,Renderer& renderer,samp::Client& client);
    void Lost();void Reset();void Shutdown();
    bool TakePreview() {const bool value=preview_;preview_=false;return value;}
    bool Open() const {return open_;}
    bool Initialized() const {return initialized_;}
    static LRESULT CALLBACK WndProc(HWND window,UINT message,WPARAM w,LPARAM l);
private:
    bool initialized_=false,open_=false,preview_=false,dirty_=false,controlsSaved_=false,mouseHook_=false,mousePositionHook_=false;
    unsigned short savedControls_{};
    HWND window_{};WNDPROC previousProc_{};void* context_{};
    uint64_t changedAt_{};
    const char* saveStatus_="Настройки сохраняются автоматически";
};
}
