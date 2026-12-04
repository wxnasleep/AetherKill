#include "Menu.h"
#include "Effects.h"
#include "Renderer.h"
#include "SampClient.h"
#include <imgui.h>
#include <backends/imgui_impl_dx9.h>
#include <backends/imgui_impl_win32.h>
#include <CPad.h>
#include <MinHook.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND,UINT,WPARAM,LPARAM);
struct RwV2d;
namespace ak {
static Menu* currentMenu=nullptr;
using UpdateMouse=void(__thiscall*)(CPad*);
static UpdateMouse originalMouse{};
using SetMousePosition=void(__cdecl*)(RwV2d*);
static SetMousePosition originalMousePosition{};
static void __fastcall MouseHook(CPad* pad,void*) {
    if(currentMenu&&currentMenu->Open()) {
        CPad::NewMouseControllerState={};CPad::OldMouseControllerState={};CPad::PCTempMouseControllerState={};return;
    }
    originalMouse(pad);
}
static void __cdecl MousePositionHook(RwV2d* position) {
    if(currentMenu&&currentMenu->Open())return;
    originalMousePosition(position);
}
bool Menu::Initialize(IDirect3DDevice9* device) {
    if(initialized_)return true;if(!device)return false;
    D3DDEVICE_CREATION_PARAMETERS params{};
    if(FAILED(device->GetCreationParameters(&params))||!params.hFocusWindow)return false;
    window_=params.hFocusWindow;
    auto* previous=ImGui::GetCurrentContext();context_=ImGui::CreateContext();
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(context_));
    auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.LogFilename=nullptr;
    io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard|ImGuiConfigFlags_NoMouseCursorChange;
    wchar_t windows[MAX_PATH]{};GetWindowsDirectoryW(windows,MAX_PATH);
    for(const auto* name:{L"segoeui.ttf",L"arial.ttf",L"tahoma.ttf"}) {
        const auto font=std::filesystem::path(windows)/L"Fonts"/name;
        if(std::filesystem::exists(font)&&io.Fonts->AddFontFromFileTTF(font.string().c_str(),18.f,nullptr,io.Fonts->GetGlyphRangesCyrillic()))break;
    }
    ImGui::StyleColorsDark();auto& style=ImGui::GetStyle();
    style.WindowRounding=12;style.FrameRounding=6;style.GrabRounding=6;
    style.WindowPadding={22,20};style.ItemSpacing={12,10};style.FramePadding={10,6};
    style.Colors[ImGuiCol_WindowBg]={0.035f,0.045f,0.075f,0.97f};
    style.Colors[ImGuiCol_Button]={0.12f,0.24f,0.38f,1.f};
    style.Colors[ImGuiCol_CheckMark]={0.18f,0.82f,0.95f,1.f};
    style.Colors[ImGuiCol_SliderGrab]={0.18f,0.72f,0.9f,1.f};
    if(!ImGui_ImplWin32_Init(window_)||!ImGui_ImplDX9_Init(device)) {
        if(io.BackendRendererUserData)ImGui_ImplDX9_Shutdown();
        if(io.BackendPlatformUserData)ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(static_cast<ImGuiContext*>(context_));context_=nullptr;ImGui::SetCurrentContext(previous);return false;
    }
    currentMenu=this;
    SetLastError(0);previousProc_=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(window_,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(&WndProc)));
    if(!previousProc_) {
        ImGui_ImplDX9_Shutdown();ImGui_ImplWin32_Shutdown();ImGui::DestroyContext(static_cast<ImGuiContext*>(context_));
        context_=nullptr;currentMenu=nullptr;ImGui::SetCurrentContext(previous);Log("Window procedure installation failed: %lu",GetLastError());return false;
    }
    // GTA SA 1.0 US: CPad::UpdateMouse from the local Plugin-SDK.
    void* address=reinterpret_cast<void*>(0x53F3C0);
    if(MH_CreateHook(address,reinterpret_cast<void*>(&MouseHook),reinterpret_cast<void**>(&originalMouse))==MH_OK) {
        if(MH_EnableHook(address)==MH_OK)mouseHook_=true;
        else {MH_RemoveHook(address);originalMouse=nullptr;}
    }
    if(!mouseHook_)Log("Mouse capture hook unavailable; another plugin may restrict menu input");
    // Idle recenters the cursor independently of CPad::UpdateMouse. Hook below
    // RsMouseSetPos because SA-MP rewrites that thunk when changing cursor mode.
    void* positionAddress=reinterpret_cast<void*>(0x7453F0);
    if(MH_CreateHook(positionAddress,reinterpret_cast<void*>(&MousePositionHook),reinterpret_cast<void**>(&originalMousePosition))==MH_OK) {
        if(MH_EnableHook(positionAddress)==MH_OK)mousePositionHook_=true;
        else {MH_RemoveHook(positionAddress);originalMousePosition=nullptr;}
    }
    if(!mousePositionHook_)Log("Cursor position hook unavailable; menu cursor may be recentered by GTA");
    initialized_=true;ImGui::SetCurrentContext(previous);Log("ImGui menu initialized; command: /3dkill");return true;
}
LRESULT CALLBACK Menu::WndProc(HWND window,UINT message,WPARAM w,LPARAM l) {
    auto* menu=currentMenu;if(!menu||!menu->previousProc_)return DefWindowProcW(window,message,w,l);
    auto* previous=ImGui::GetCurrentContext();ImGui::SetCurrentContext(static_cast<ImGuiContext*>(menu->context_));
    if(menu->open_||message==WM_SETFOCUS||message==WM_KILLFOCUS||message==WM_CAPTURECHANGED)
        ImGui_ImplWin32_WndProcHandler(window,message,w,l);
    const bool input=(message>=WM_MOUSEFIRST&&message<=WM_MOUSELAST)||(message>=WM_KEYFIRST&&message<=WM_KEYLAST)||message==WM_INPUT;
    const bool consume=menu->open_&&input;
    if(menu->open_&&message==WM_KEYDOWN&&w==VK_ESCAPE)menu->open_=false;
    if(message==WM_KILLFOCUS)menu->open_=false;
    ImGui::SetCurrentContext(previous);
    if(consume)return message==WM_INPUT?DefWindowProcW(window,message,w,l):0;
    return CallWindowProcW(menu->previousProc_,window,message,w,l);
}
void Menu::Input() {
    if(!initialized_)return;
    const bool focused=GetForegroundWindow()==window_;
    if(!focused)open_=false;
    auto* pad=CPad::GetPad(0);
    if(open_) {
        if(!controlsSaved_){savedControls_=pad->DisablePlayerControls;controlsSaved_=true;ReleaseCapture();}
        pad->DisablePlayerControls|=1;pad->Clear(false,true);
        ClipCursor(nullptr);
    } else if(controlsSaved_) {
        pad->DisablePlayerControls=static_cast<unsigned short>((pad->DisablePlayerControls&~1u)|(savedControls_&1u));controlsSaved_=false;
        CPad::NewMouseControllerState={};CPad::OldMouseControllerState={};
        if(GetCapture()==window_)ReleaseCapture();
    }
}
void Menu::Lost() {
    if(!initialized_)return;auto* previous=ImGui::GetCurrentContext();ImGui::SetCurrentContext(static_cast<ImGuiContext*>(context_));
    ImGui_ImplDX9_InvalidateDeviceObjects();ImGui::SetCurrentContext(previous);
}
void Menu::Reset() {
    if(!initialized_)return;auto* previous=ImGui::GetCurrentContext();ImGui::SetCurrentContext(static_cast<ImGuiContext*>(context_));
    ImGui_ImplDX9_CreateDeviceObjects();ImGui::SetCurrentContext(previous);
}
void Menu::Shutdown() {
    if(!initialized_)return;
    open_=false;
    if(GetCapture()==window_)ReleaseCapture();
    if(controlsSaved_) {auto* pad=CPad::GetPad(0);pad->DisablePlayerControls=static_cast<unsigned short>((pad->DisablePlayerControls&~1u)|(savedControls_&1u));controlsSaved_=false;}
    if(mouseHook_){MH_DisableHook(reinterpret_cast<void*>(0x53F3C0));MH_RemoveHook(reinterpret_cast<void*>(0x53F3C0));mouseHook_=false;}
    if(mousePositionHook_){MH_DisableHook(reinterpret_cast<void*>(0x7453F0));MH_RemoveHook(reinterpret_cast<void*>(0x7453F0));mousePositionHook_=false;}
    if(window_&&previousProc_&&reinterpret_cast<WNDPROC>(GetWindowLongPtrW(window_,GWLP_WNDPROC))==&WndProc)
        SetWindowLongPtrW(window_,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(previousProc_));
    auto* previous=ImGui::GetCurrentContext();auto* own=static_cast<ImGuiContext*>(context_);ImGui::SetCurrentContext(own);
    ImGui_ImplDX9_Shutdown();ImGui_ImplWin32_Shutdown();ImGui::DestroyContext(own);
    ImGui::SetCurrentContext(previous==own?nullptr:previous);initialized_=false;context_=nullptr;currentMenu=nullptr;
}
void Menu::Draw(Config& config,const std::filesystem::path& path,Effects& effects,Renderer& renderer,samp::Client& client) {
    if(!initialized_)return;
    const uint64_t now=GetTickCount64();
    if(dirty_&&now-changedAt_>900) {saveStatus_=config.Save(path)?"Настройки сохранены":"Не удалось сохранить: проверь папку ASI";dirty_=false;}
    if(!open_)return;
    auto* previous=ImGui::GetCurrentContext();ImGui::SetCurrentContext(static_cast<ImGuiContext*>(context_));
    auto& io=ImGui::GetIO();io.MouseDrawCursor=true;
    ImGui_ImplDX9_NewFrame();ImGui_ImplWin32_NewFrame();ImGui::NewFrame();
    const ImVec2 display=io.DisplaySize;
    ImGui::SetNextWindowSize({std::min(780.f,display.x-24.f),std::min(720.f,display.y-24.f)},ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos({display.x*0.5f,display.y*0.5f},ImGuiCond_FirstUseEver,{0.5f,0.5f});
    bool changed=false;
    if(ImGui::Begin("AETHER / ЭФФЕКТЫ УБИЙСТВА",&open_,ImGuiWindowFlags_NoCollapse)) {
        ImGui::TextColored({0.25f,0.83f,1.f,1.f},"Кинематографичные эффекты исчезновения");
        ImGui::SameLine();ImGui::TextDisabled("  |  /3dkill  |  Esc: закрыть");
        changed|=ImGui::Checkbox("Включить эффекты",&config.enabled);
        ImGui::SameLine();ImGui::BeginDisabled(!config.enabled);
        if(ImGui::Button("Показать рядом"))preview_=true;
        ImGui::EndDisabled();
        ImGui::SameLine();if(ImGui::Button("Очистить эффекты")){client.RestorePlayers();effects.Clear();}
        ImGui::Separator();
        ImGui::SetNextItemWidth(330);
        if(ImGui::BeginCombo("Вариация эффекта",VariationNames[config.variation])) {
            for(int i=0;i<static_cast<int>(Variation::Count);++i)
                if(i!=static_cast<int>(Variation::Reserved)&&i!=static_cast<int>(Variation::Flash)&&ImGui::Selectable(VariationNames[i],config.variation==i)){config.variation=i;changed=true;}
            ImGui::EndCombo();
        }
        changed|=ImGui::Checkbox("Случайный эффект при каждом срабатывании",&config.randomEffect);
        if(config.randomEffect)ImGui::TextDisabled("Все десять эффектов без повторения подряд. Предпросмотр показывает выбранный вариант.");
        if(ImGui::BeginTabBar("Настройки")) {
            if(ImGui::BeginTabItem("Эффект")) {
                if(config.variation==0) {
                    ImGui::SetNextItemWidth(330);
                    if(ImGui::BeginCombo("Стиль растворения",ModeNames[config.mode])) {
                        for(int i=0;i<static_cast<int>(Mode::Count);++i)if(ImGui::Selectable(ModeNames[i],config.mode==i)){config.mode=i;changed=true;}
                        ImGui::EndCombo();
                    }
                    changed|=ImGui::Checkbox("Случайный стиль при каждом срабатывании",&config.randomMode);
                }
                auto& s=config.variation==0?config.styles[config.mode]:config.variationStyles[config.variation-1];
                constexpr const char* descriptions[]={
                    "Исходный эффект со всеми прежними стилями и сохранёнными настройками. Модель превращается в светящуюся поверхность, частицы и вспышки.",
                    "",
                    "Настоящие треугольники модели разлетаются в разные стороны и вращаются. Геометрия остаётся осколками, а не превращается в пыль.",
                    "Светящийся силуэт сохраняет форму и позу модели, поднимается в небо и постепенно растворяется.",
                    "Модель становится яркой, затем ровно на два кадра белой и исчезает со световым ударом.",
                    "Диагональный удар разрезает модель. Две цельные половины расходятся, открывая светящиеся срезы.",
                    "Модель плавится сверху вниз, превращается в жидкость и стекает в светящуюся лужу, которая растекается, идёт кругами и испаряется.",
                    "Фронт кристаллизации идёт от центра, тело застывает льдом, затем распадается на грани, падает и разбивается об пол.",
                    "Сканирующая плоскость поднимается по телу и собирает его из кубов, затем кубы взлетают и исчезают.",
                    "Тело закручивается в водоворот, спиральные потоки света затягиваются в точку на груди, затем следует вспышка.",
                    "Тело превращается в светящийся каркас, поднимается в небо и рассыпается мерцающими звёздами.",
                    "Тело становится серой пепельной статуей, ветер сдувает её слой за слоем от головы к ногам, оставляя тлеющие края."};
                ImGui::TextWrapped("%s",descriptions[config.variation]);
                const bool fixedLength=config.variation==static_cast<int>(Variation::Rift);
                ImGui::BeginDisabled(fixedLength);
                changed|=ImGui::SliderFloat("Длительность эффекта",&s.duration,1.2f,10.f,"%.2f с");
                ImGui::EndDisabled();
                if(fixedLength)ImGui::TextDisabled("Длительность разреза фиксирована: он настроен так, чтобы всегда выглядеть одинаково хорошо.");
                changed|=ImGui::SliderFloat("Время преобразования модели",&s.dissolve,0.05f,2.5f,"%.2f с");
                if(config.variation==static_cast<int>(Variation::Flash))changed|=ImGui::SliderFloat("Яркая фаза до белой вспышки",&s.hold,.1f,3.f,"%.2f с");
                const bool fragments=config.variation==static_cast<int>(Variation::Fragments);
                ImGui::BeginDisabled(config.variation!=0&&config.variation!=static_cast<int>(Variation::Soul)&&!fragments);
                changed|=ImGui::SliderInt(fragments?"Лимит треугольников":"Количество частиц",&s.particles,100,6000);
                changed|=ImGui::SliderFloat(fragments?"Масштаб осколков":"Размер частиц",&s.size,0.005f,0.16f,fragments?"%.3f":"%.3f м");
                ImGui::EndDisabled();
                if(fragments)ImGui::TextDisabled("Осколки: настоящие треугольники модели; масштаб 0,025 = исходный размер.");
                if(config.variation!=static_cast<int>(Variation::Press))
                    changed|=ImGui::SliderFloat("Подъём вверх",&s.lift,0.f,8.f,"%.2f");
                const char* spreadLabel=config.variation==static_cast<int>(Variation::Soul)?"Покачивание и длина следа":"Разброс в стороны";
                ImGui::BeginDisabled(config.variation==static_cast<int>(Variation::Press));
                changed|=ImGui::SliderFloat(spreadLabel,&s.spread,0.f,6.f,"%.2f");
                changed|=ImGui::SliderFloat("Вращение / закручивание",&s.spin,-6.f,6.f,"%.2f");
                ImGui::EndDisabled();
                {
                    static const char* const tuneLabels[][3]={
                        {"Рост граней кристалла","Задержка до раскола","Блеск граней"},
                        {"Размер кубов","Разлёт кубов","Цветовой сбой"},
                        {"Высота точки втягивания","Количество колец","Скорость колец"},
                        {"Плотность звёзд","Яркость каркаса","Мерцание"},
                        {"Направление ветра","Завихрения","Тлеющие края"}};
                    const int first=static_cast<int>(Variation::Crystal);
                    if(config.variation>=first) {
                        ImGui::SeparatorText("Особые параметры");
                        for(int i=0;i<3;++i)changed|=ImGui::SliderFloat(tuneLabels[config.variation-first][i],&s.tune[i],0.f,1.f,"%.2f");
                    }
                }
                changed|=ImGui::ColorEdit3("Основной цвет",&s.primary.r);changed|=ImGui::ColorEdit3("Дополнительный цвет",&s.secondary.r);
                if(ImGui::Button("Сбросить настройки этого стиля")){
                    const Config defaults;
                    s=config.variation==0?defaults.styles[config.mode]:defaults.variationStyles[config.variation-1];changed=true;
                }
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Свет и свечение")) {
                auto& bloom=config.variation==0?config.bloom:config.variationGlow[config.variation-1].bloom;
                auto& strength=config.variation==0?config.bloomStrength:config.variationGlow[config.variation-1].strength;
                auto& radius=config.variation==0?config.bloomRadius:config.variationGlow[config.variation-1].radius;
                auto& streaks=config.variation==0?config.streaks:config.variationGlow[config.variation-1].streaks;
                ImGui::TextDisabled("Размытое свечение отключено: оно ломало внешнее освещение и AO игры.");
                (void)bloom;
                changed|=ImGui::SliderFloat("Интенсивность свечения",&strength,0.f,3.f,"%.2f");
                changed|=ImGui::SliderFloat("Радиус свечения",&radius,0.5f,4.f,"%.2f");
                changed|=ImGui::Checkbox("Вытянутые световые лучи",&streaks);
                ImGui::TextDisabled("Мир всегда перекрывает эффекты и размытое свечение.");
                auto& s=config.variation==0?config.styles[config.mode]:config.variationStyles[config.variation-1];
                ImGui::SeparatorText(config.variation==0?ModeNames[config.mode]:VariationNames[config.variation]);
                changed|=ImGui::SliderFloat("Яркость света",&s.light,0.f,4.f,"%.2f");
                changed|=ImGui::SliderFloat("Время нарастания света",&s.attack,0.02f,1.f,"%.2f с");
                changed|=ImGui::SliderFloat("Удержание яркости",&s.hold,0.1f,3.f,"%.2f с");
                changed|=ImGui::SliderFloat("Время затухания света",&s.decay,0.3f,5.f,"%.2f с");
                ImGui::TextWrapped("Свет плавно нарастает, удерживает яркость и затухает. Свечение сохраняется отдельно для каждой вариации, огибающая света сохраняется отдельно для каждого стиля.");
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Срабатывание и лимиты")) {
#ifdef AK_AMAZING
                ImGui::TextWrapped("Версия для Amazing Online. Эффект запускается, когда вы попадаете из Desert Eagle по игроку, у которого меньше заданного здоровья. Игрок не удаляется и не скрывается: Amazing убирает его сам.");
                changed|=ImGui::SliderFloat("Здоровье цели меньше",&config.amazingMaxHealth,1.f,200.f,"%.0f");
                changed|=ImGui::SliderFloat("Скрывать игрока на",&config.amazingHideSeconds,0.1f,5.f,"%.2f с");
                ImGui::TextDisabled("Вместе с игроком скрываются все прикреплённые к нему предметы (шапки, очки, рюкзаки).");
                changed|=ImGui::SliderInt("ID оружия 1",&config.amazingWeaponA,0,255);
                changed|=ImGui::SliderInt("ID оружия 2",&config.amazingWeaponB,0,255);
                ImGui::TextDisabled("Меню открывается командой /3dkill в чате.");
#else
                ImGui::TextWrapped("Эффект запускается, когда ваше попадание добивает игрока: его здоровье и броня не больше урона оружия. Анимации смерти не используются.");
                ImGui::TextDisabled("Урон в SA-MP: M4 9,90, снайперка 41,25, Desert Eagle 46,20, винтовка 24,75, кулак 1,32.");
                ImGui::TextDisabled("Убитый вами игрок скрывается до своего возрождения и возвращается, если остался жив.");
                changed|=ImGui::SliderFloat("Скрывать умерших игроков на",&config.deathHideSeconds,0.f,10.f,"%.1f с");
                ImGui::TextDisabled("Любой игрок, который умер, скрывается на это время: так пропадают тела, застывшие в анимации (0 = выключено).");
#endif
                changed|=ImGui::SliderFloat("Максимальная дистанция",&config.maxDistance,5.f,250.f,"%.0f м");
                changed|=ImGui::SliderInt("Одновременные эффекты",&config.maxEffects,1,12);
                ImGui::TextDisabled("Общий лимит частиц: 24 000. Команда в чате: /3dkill.");
                ImGui::TextWrapped("Частицы и осколки сталкиваются с миром: на полу рассыпаются, у стен останавливаются и затухают. Душа сохраняет последнюю свободную позу.");
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem("Диагностика")) {
                ImGui::TextWrapped("%s",client.Version().c_str());ImGui::TextWrapped("Сеть: %s",client.Status().c_str());
                ImGui::TextWrapped("Отрисовка: %s",renderer.Status().c_str());ImGui::Text("Локальный игрок: %u",client.LocalId());
                ImGui::Text("Активные эффекты: %zu / частицы: %zu",effects.ActiveCount(),effects.ParticleCount());ImGui::Text("Передано вершин: %zu",renderer.VertexCount());
                ImGui::TextWrapped("Обработчики и структура игроков определяются по загруженной SA-MP. При неизвестном или неоднозначном коде сетевые перехваты отключаются, предпросмотр остаётся доступен.");
                ImGui::TextWrapped("GTA SA 1.0 US x86. Совместимость каждой сборки SA-MP проверяется отдельно.");
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::Separator();
        if(ImGui::Button("Сохранить сейчас")){config.Clamp();saveStatus_=config.Save(path)?"Настройки сохранены":"Не удалось сохранить настройки";dirty_=false;}
        ImGui::SameLine();ImGui::TextDisabled("%s",saveStatus_);
    }
    ImGui::End();
    if(changed){config.Clamp();dirty_=true;changedAt_=now;saveStatus_="Есть несохранённые изменения...";}
    ImGui::Render();ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
    io.MouseDrawCursor=false;ImGui::SetCurrentContext(previous);
}
}
