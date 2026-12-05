#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>

#include "Plugin.hpp"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include <numbers>
#include <new>

namespace massa {
namespace {

constexpr int width = 920, height = 534;
constexpr COLORREF backdrop = RGB(25, 30, 40);
constexpr COLORREF panel = RGB(246, 241, 232);
constexpr COLORREF outline = RGB(214, 205, 190);
constexpr COLORREF paper = RGB(255, 251, 243);
constexpr COLORREF ink = RGB(30, 40, 54);
constexpr COLORREF muted = RGB(91, 94, 99);
constexpr COLORREF soft = RGB(169, 178, 191);
constexpr COLORREF tonePanel = RGB(37, 46, 60);
constexpr COLORREF toneOutline = RGB(80, 95, 113);
constexpr COLORREF blue = RGB(40, 83, 106);
constexpr COLORREF accent = RGB(255, 156, 116);

struct Box {
    int x, y, w, h;

    bool contains(int px, int py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

struct Control {
    int param;
    const wchar_t* label;
    Box bounds;
};

constexpr Control menus[] {
    {Set, L"GENRE", {128, 270, 271, 35}}, {Key, L"KEY", {412, 270, 99, 35}},
    {Style, L"STYLE", {564, 270, 179, 35}}, {Variation, L"VARIATION", {754, 270, 121, 35}}
};
constexpr Control toggles[] {
    {Chord, L"CHORD", {338, 230, 81, 26}}, {Hold, L"HOLD", {430, 230, 81, 26}},
    {StyleOn, L"STYLE ON", {776, 230, 99, 26}}
};
constexpr const wchar_t* knobNames[] {
    L"CUTOFF", L"RES", L"FILTER ENV", L"DECAY", L"CHORUS", L"DELAY", L"REVERB", L"OUTPUT"
};
constexpr Box swingControl {564, 342, 311, 26};
constexpr Box genreNumber {44, 270, 72, 35};
constexpr Box soundNumber {707, 112, 168, 76};
constexpr Box pad(int index) { return {44 + index * 39, 325, 36, 45}; }
constexpr Box soundButton(int row, int index) { return {151 + index * 65, 119 + row * 38, 57, 30}; }
constexpr Box knob(int index) { return {44 + index * 104, 416, 100, 92}; }

class Canvas {
public:
    explicit Canvas(HDC device) : dc(device) {}

    void box(Box b, COLORREF fill, COLORREF stroke, int radius = 8) const {
        const auto brush = CreateSolidBrush(fill);
        const auto pen = CreatePen(PS_SOLID, 1, stroke);
        const auto oldBrush = SelectObject(dc, brush);
        const auto oldPen = SelectObject(dc, pen);
        RoundRect(dc, b.x, b.y, b.x + b.w, b.y + b.h, radius, radius);
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(pen);
        DeleteObject(brush);
    }

    void label(Box b, const wchar_t* value, COLORREF color, HFONT font, unsigned align = DT_LEFT) const {
        const auto previous = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
        RECT area {b.x, b.y, b.x + b.w, b.y + b.h};
        DrawTextW(dc, value, -1, &area, align | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, previous);
    }

    void line(int x, int y, int endX, int endY, COLORREF color, int weight = 1) const {
        const auto pen = CreatePen(PS_SOLID, weight, color);
        const auto previous = SelectObject(dc, pen);
        MoveToEx(dc, x, y, nullptr);
        LineTo(dc, endX, endY);
        SelectObject(dc, previous);
        DeleteObject(pen);
    }

    void arc(int x, int y, double radius, double start, double span, COLORREF color, int weight) const {
        if (span <= 0) return;
        const auto pen = CreatePen(PS_SOLID, weight, color);
        const auto previous = SelectObject(dc, pen);
        const int slices = std::max(2, static_cast<int>(span * 10));
        for (int i = 0; i <= slices; ++i) {
            const double angle = start + span * i / slices;
            const int px = x + static_cast<int>(std::lround(std::cos(angle) * radius));
            const int py = y + static_cast<int>(std::lround(std::sin(angle) * radius));
            if (i == 0) MoveToEx(dc, px, py, nullptr);
            else LineTo(dc, px, py);
        }
        SelectObject(dc, previous);
        DeleteObject(pen);
    }

private:
    HDC dc;
};

HFONT font(int size, int weight) {
    return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

class Editor final : public IPlugView, public IPlugViewContentScaleSupport {
public:
    explicit Editor(Controller& owner) : controller(owner) { controller.addRef(); }
    ~Editor() {
        removed();
        setFrame(nullptr);
        controller.release();
        for (auto handle : {titleFont, sectionFont, labelFont, bodyFont, smallFont, readoutFont}) DeleteObject(handle);
    }

    tresult PLUGIN_API queryInterface(const TUID id, void** result) override {
        if (!result) return kInvalidArgument;
        if (matches(id, FUnknown_iid) || matches(id, IPlugView_iid))
            return expose(this, static_cast<IPlugView*>(this), result);
        if (matches(id, IPlugViewContentScaleSupport_iid))
            return expose(this, static_cast<IPlugViewContentScaleSupport*>(this), result);
        *result = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++refs; }
    uint32 PLUGIN_API release() override {
        const auto count = --refs;
        if (count == 0) delete this;
        return count;
    }

    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override {
        return type && std::strcmp(type, kPlatformTypeHWND) == 0 ? kResultOk : kResultFalse;
    }
    tresult PLUGIN_API attached(void* parent, FIDString type) override {
        if (window || !parent || isPlatformTypeSupported(type) != kResultOk) return kInvalidArgument;
        const auto module = editorModule();
        WNDCLASSW cls {};
        cls.style = CS_DBLCLKS;
        cls.lpfnWndProc = &Editor::message;
        cls.hInstance = module;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = windowClass;
        if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return kResultFalse;
        const auto size = viewSize();
        window = CreateWindowExW(0, windowClass, L"MASSA", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
            0, 0, size.getWidth(), size.getHeight(), static_cast<HWND>(parent), nullptr, module, this);
        if (!window) {
            UnregisterClassW(windowClass, module);
            return kResultFalse;
        }
        SetTimer(window, 1, 45, nullptr);
        return kResultOk;
    }
    tresult PLUGIN_API removed() override {
        if (window) {
            finishNumberEdit(false);
            endGesture();
            stopPreview();
            DestroyWindow(window);
            window = nullptr;
            UnregisterClassW(windowClass, editorModule());
        }
        return kResultOk;
    }
    tresult PLUGIN_API onWheel(float) override { return kResultFalse; }
    tresult PLUGIN_API onKeyDown(char16, int16, int16) override { return kResultFalse; }
    tresult PLUGIN_API onKeyUp(char16, int16, int16) override { return kResultFalse; }
    tresult PLUGIN_API getSize(ViewRect* size) override {
        if (!size) return kInvalidArgument;
        *size = viewSize();
        return kResultOk;
    }
    tresult PLUGIN_API onSize(ViewRect* size) override {
        if (!size || size->getWidth() <= 0 || size->getHeight() <= 0) return kInvalidArgument;
        if (window) {
            finishNumberEdit(true);
            SetWindowPos(window, nullptr, 0, 0, size->getWidth(), size->getHeight(),
                SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
            redraw();
        }
        return kResultOk;
    }
    tresult PLUGIN_API onFocus(TBool state) override {
        if (!state && !gestureActive()) stopPreview();
        return kResultOk;
    }
    tresult PLUGIN_API setFrame(IPlugFrame* next) override {
        replaceRef(frame, next);
        return kResultOk;
    }
    tresult PLUGIN_API canResize() override { return kResultFalse; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* size) override { return getSize(size); }
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor factor) override {
        if (!std::isfinite(factor) || factor < .5f || factor > 4.f) return kInvalidArgument;
        scale = factor;
        auto size = viewSize();
        if (frame && window) frame->resizeView(this, &size);
        return kResultOk;
    }

private:
    static constexpr wchar_t windowClass[] = L"Massa.Audio.Editor.1";

    static HMODULE editorModule() {
        HMODULE module = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            windowClass, &module);
        return module;
    }

    ViewRect viewSize() const {
        return {0, 0, static_cast<int>(std::lround(width * scale)), static_cast<int>(std::lround(height * scale))};
    }

    void redraw() { if (window) InvalidateRect(window, nullptr, FALSE); }

    void paint() {
        PAINTSTRUCT paintInfo {};
        const auto display = BeginPaint(window, &paintInfo);
        RECT bounds {};
        GetClientRect(window, &bounds);
        if (bounds.right <= 0 || bounds.bottom <= 0) {
            EndPaint(window, &paintInfo);
            return;
        }
        const auto memory = CreateCompatibleDC(display);
        const auto bitmap = CreateCompatibleBitmap(display, bounds.right, bounds.bottom);
        if (!memory || !bitmap) {
            if (memory) DeleteDC(memory);
            if (bitmap) DeleteObject(bitmap);
            EndPaint(window, &paintInfo);
            return;
        }
        const auto oldBitmap = SelectObject(memory, bitmap);
        SetMapMode(memory, MM_ANISOTROPIC);
        SetWindowExtEx(memory, width, height, nullptr);
        SetViewportExtEx(memory, bounds.right, bounds.bottom, nullptr);
        for (int i = 0; i < ParamCount; ++i) displayed[i] = controller.value(i);
        draw(Canvas(memory));
        SetMapMode(memory, MM_TEXT);
        BitBlt(display, 0, 0, bounds.right, bounds.bottom, memory, 0, 0, SRCCOPY);
        SelectObject(memory, oldBitmap);
        DeleteObject(bitmap);
        DeleteDC(memory);
        EndPaint(window, &paintInfo);
    }

    void draw(const Canvas& cv) const {
        cv.box({0, 0, width + 1, height + 1}, backdrop, backdrop, 1);
        cv.box({26, 25, 9, 29}, accent, accent, 4);
        cv.label({47, 17, 137, 44}, L"MASSA", paper, titleFont);
        cv.label({193, 26, 320, 29}, L"CHORD SYNTHESIZER", soft, labelFont);

        cv.box({26, 77, 868, 128}, panel, panel, 14);
        cv.box({26, 220, 504, 169}, panel, panel, 14);
        cv.box({546, 220, 348, 169}, panel, panel, 14);
        cv.box({26, 403, 868, 115}, tonePanel, toneOutline, 14);
        cv.label({44, 88, 110, 23}, L"Sound", ink, sectionFont);
        cv.label({44, 230, 154, 23}, L"Harmony", ink, sectionFont);
        cv.label({564, 230, 130, 23}, L"Phrase", ink, sectionFont);

        drawSounds(cv);
        cv.box(genreNumber, blue, blue);
        const auto genre = numberText(plain(Set, displayed[Set]) + 1, 3);
        cv.label({44, 253, 120, 14}, L"GENRE", muted, smallFont);
        cv.label(genreNumber, genre.c_str(), paper, readoutFont, DT_CENTER);

        for (const auto& menu : menus) {
            const auto b = menu.bounds;
            const auto value = valueText(menu.param, displayed[menu.param]);
            const auto* label = menu.param == Set ? chordSets[plain(Set, displayed[Set])].genre : value.c_str();
            if (menu.param != Set) cv.label({b.x, b.y - 17, b.w, 14}, menu.label, muted, smallFont);
            cv.box(b, paper, outline);
            cv.label({b.x + 10, b.y, b.w - 30, b.h}, label, ink, bodyFont);
            const int x = b.x + b.w - 14, y = b.y + b.h / 2;
            cv.line(x - 3, y - 1, x, y + 2, muted);
            cv.line(x, y + 2, x + 4, y - 2, muted);
        }
        for (const auto& toggle : toggles) {
            const bool on = displayed[toggle.param] > 0;
            const auto fill = on ? blue : paper;
            cv.box(toggle.bounds, fill, on ? blue : outline);
            cv.label(toggle.bounds, toggle.label, on ? paper : muted, labelFont, DT_CENTER);
        }

        constexpr bool blackKeys[] {false,true,false,true,false,false,true,false,true,false,true,false};
        for (int i = 0; i < 12; ++i) {
            const auto b = pad(i);
            const bool selected = i == playingNote;
            const bool black = blackKeys[i];
            const auto fill = selected ? accent : black ? ink : paper;
            cv.box(b, fill, selected ? blue : black ? ink : outline, 7);
            cv.label({b.x, b.y + 20, b.w, 22}, noteNames[i], black && !selected ? paper : ink, bodyFont, DT_CENTER);
            if (i == playingNote) cv.box({b.x + 9, b.y + 8, 9, 5}, blue, blue, 4);
        }
        cv.label({swingControl.x, 322, 160, 19}, L"SWING", muted, smallFont);
        const auto swingText = valueText(Swing, displayed[Swing]);
        cv.label({822, 322, 53, 19}, swingText.c_str(), ink, bodyFont, DT_RIGHT);
        const int swingX = swingControl.x + 8 + static_cast<int>(displayed[Swing] * (swingControl.w - 16));
        cv.line(572, 355, 868, 355, outline, 4);
        cv.line(572, 355, swingX, 355, blue, 4);
        cv.box({swingX - 6, 349, 13, 13}, blue, blue, 13);

        constexpr double angleStart = std::numbers::pi * .75;
        constexpr double angleSpan = std::numbers::pi * 1.5;
        for (int i = 0; i <= Level - Cutoff; ++i) {
            const int id = Cutoff + i;
            const auto b = knob(i);
            const int x = b.x + b.w / 2, y = 467;
            const double amount = displayed[id];
            const auto text = valueText(id, amount);
            cv.label({b.x, b.y, b.w, 15}, knobNames[i], soft, smallFont, DT_CENTER);
            cv.arc(x, y, 23, angleStart, angleSpan, toneOutline, 3);
            cv.arc(x, y, 23, angleStart, angleSpan * amount, accent, 3);
            cv.box({x - 17, y - 17, 35, 35}, backdrop, toneOutline, 35);
            const double angle = angleStart + angleSpan * amount;
            cv.line(x + static_cast<int>(8 * std::cos(angle)), y + static_cast<int>(8 * std::sin(angle)),
                x + static_cast<int>(15 * std::cos(angle)), y + static_cast<int>(15 * std::sin(angle)), accent, 2);
            cv.label({b.x, 492, b.w, 20}, text.c_str(), paper, bodyFont, DT_CENTER);
        }
    }

    void drawSounds(const Canvas& cv) const {
        const int patch = plain(Patch, displayed[Patch]);
        const auto label = valueText(Patch, displayed[Patch]);
        cv.label({44, 119, 106, 30}, L"BANK", muted, labelFont);
        cv.label({44, 157, 106, 30}, L"NUMBER", muted, labelFont);
        cv.box(soundNumber, ink, ink, 12);
        cv.label({707, 113, 168, 55}, label.c_str(), accent, titleFont, DT_CENTER);
        const auto absolute = numberText(patch + 1) + L" / 64";
        cv.label({707, 165, 168, 15}, absolute.c_str(), soft, labelFont, DT_CENTER);
        for (int row = 0; row < 2; ++row) {
            const int active = row == 0 ? patch / 8 : patch % 8;
            for (int i = 0; i < 8; ++i) {
                const auto button = soundButton(row, i);
                const auto text = std::to_wstring(i + 1);
                cv.box(button, i == active ? blue : paper, i == active ? blue : outline);
                cv.label(button, text.c_str(), i == active ? paper : ink, bodyFont, DT_CENTER);
            }
        }
    }

    void set(int id, double value) {
        controller.begin(id);
        controller.change(id, value);
        controller.end(id);
        redraw();
    }

    void showMenu(int id, Box anchor) {
        auto* menu = CreatePopupMenu();
        if (!menu) return;
        const int current = plain(id, controller.value(id));
        const auto append = [&](HMENU target, int index, const wchar_t* text) {
            AppendMenuW(target, MF_STRING | (index == current ? MF_CHECKED : 0), index + 1, text);
        };
        if (id == Set) {
            for (int group = 0; group < 10; ++group) {
                auto* submenu = CreatePopupMenu();
                if (!submenu) continue;
                for (int item = 0; item < 10; ++item) {
                    const int index = group * 10 + item;
                    const auto label = valueText(id, normalized(id, index));
                    append(submenu, index, label.c_str());
                }
                const auto groupLabel = numberText(group * 10 + 1, 3) + L"–" + numberText((group + 1) * 10, 3);
                AppendMenuW(menu, MF_POPUP | (current / 10 == group ? MF_CHECKED : 0),
                    reinterpret_cast<UINT_PTR>(submenu), groupLabel.c_str());
            }
        } else {
            for (int index = 0; index <= divisions(id); ++index) {
                const auto label = valueText(id, normalized(id, index));
                append(menu, index, label.c_str());
            }
        }
        RECT area {};
        GetClientRect(window, &area);
        POINT point {anchor.x * area.right / width, (anchor.y + anchor.h) * area.bottom / height};
        ClientToScreen(window, &point);
        const int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN,
            point.x, point.y, 0, window, nullptr);
        DestroyMenu(menu);
        if (choice > 0) set(id, normalized(id, choice - 1));
    }

    void editNumber(int id, Box bounds) {
        if (numberEditor) return;
        RECT area {};
        GetClientRect(window, &area);
        const auto text = id == Patch ? valueText(id, controller.value(id))
            : numberText(plain(id, controller.value(id)) + 1, 3);
        bounds.y += (bounds.h - 35) / 2;
        const auto flags = WS_CHILD | WS_VISIBLE | WS_BORDER | ES_CENTER | (id == Set ? ES_NUMBER : 0);
        numberEditor = CreateWindowExW(0, L"EDIT", text.c_str(), flags,
            bounds.x * area.right / width, bounds.y * area.bottom / height,
            bounds.w * area.right / width, 35 * area.bottom / height,
            window, nullptr, editorModule(), nullptr);
        if (!numberEditor) return;
        editedNumber = id;
        SetWindowLongPtrW(numberEditor, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        numberProcedure = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(numberEditor, GWLP_WNDPROC,
            reinterpret_cast<LONG_PTR>(&Editor::numberMessage)));
        numberFont = font(std::max(12, static_cast<int>(23 * area.bottom / height)), FW_SEMIBOLD);
        SendMessageW(numberEditor, WM_SETFONT, reinterpret_cast<WPARAM>(numberFont), TRUE);
        SendMessageW(numberEditor, EM_SETLIMITTEXT, 3, 0);
        SetFocus(numberEditor);
        SendMessageW(numberEditor, EM_SETSEL, 0, -1);
    }

    void finishNumberEdit(bool commit, bool keepIfInvalid = false) {
        if (!numberEditor) return;
        const int id = editedNumber;
        double normalizedValue = 0;
        if (commit) {
            wchar_t text[4] {};
            GetWindowTextW(numberEditor, text, 4);
            vst::String128 input {};
            copyText(input, text);
            if (controller.getParamValueByString(specs[id].vstId, input, normalizedValue) != kResultOk) {
                if (keepIfInvalid) {
                    SendMessageW(numberEditor, EM_SETSEL, 0, -1);
                    return;
                }
                commit = false;
            }
        }
        const auto input = numberEditor;
        numberEditor = nullptr;
        DestroyWindow(input);
        DeleteObject(numberFont);
        numberFont = nullptr;
        if (commit) set(id, normalizedValue);
        redraw();
    }

    static LRESULT CALLBACK numberMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<Editor*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_GETDLGCODE) return DLGC_WANTALLKEYS;
        if (msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE)) {
            self->finishNumberEdit(wParam == VK_RETURN, true);
            return 0;
        }
        if (msg == WM_KILLFOCUS && self->numberEditor == hwnd) {
            self->finishNumberEdit(true);
            return 0;
        }
        if (msg == WM_NCDESTROY && self->numberEditor == hwnd) {
            self->numberEditor = nullptr;
            DeleteObject(self->numberFont);
            self->numberFont = nullptr;
        }
        return CallWindowProcW(self->numberProcedure, hwnd, msg, wParam, lParam);
    }

    int continuousAt(int x, int y) const {
        if (swingControl.contains(x, y)) return Swing;
        for (int i = 0; i <= Level - Cutoff; ++i) if (knob(i).contains(x, y)) return Cutoff + i;
        return -1;
    }

    void mouseDown(int x, int y) {
        if (genreNumber.contains(x, y)) {
            editNumber(Set, genreNumber);
            return;
        }
        if (soundNumber.contains(x, y)) {
            editNumber(Patch, soundNumber);
            return;
        }
        const int patch = plain(Patch, controller.value(Patch));
        for (int i = 0; i < 8; ++i) {
            if (soundButton(0, i).contains(x, y)) {
                set(Patch, normalized(Patch, i * 8 + patch % 8));
                return;
            }
            if (soundButton(1, i).contains(x, y)) {
                set(Patch, normalized(Patch, (patch / 8) * 8 + i));
                return;
            }
        }
        for (const auto& toggle : toggles) {
            if (!toggle.bounds.contains(x, y)) continue;
            set(toggle.param, 1 - controller.value(toggle.param));
            return;
        }
        for (const auto& menu : menus) {
            if (!menu.bounds.contains(x, y)) continue;
            showMenu(menu.param, menu.bounds);
            return;
        }
        for (int i = 0; i < 12; ++i) {
            if (!pad(i).contains(x, y)) continue;
            playingNote = i;
            controller.audition(60 + i);
            SetCapture(window);
            redraw();
            return;
        }
        drag = continuousAt(x, y);
        if (!gestureActive()) return;
        startValue = controller.value(drag);
        startY = y;
        controller.begin(drag);
        SetCapture(window);
        mouseMove(x, y);
    }

    void mouseMove(int x, int y) {
        if (!gestureActive()) return;
        const double value = drag == Swing ? (x - (swingControl.x + 8)) / double(swingControl.w - 16)
            : startValue + (startY - y) / (GetKeyState(VK_SHIFT) < 0 ? 720.0 : 155.0);
        controller.change(drag, value);
        redraw();
    }

    bool gestureActive() const { return drag >= 0; }
    void endGesture() {
        if (!gestureActive()) return;
        controller.end(drag);
        drag = -1;
    }
    void stopPreview() {
        if (playingNote < 0) return;
        playingNote = -1;
        controller.audition(-1);
        redraw();
    }
    void finishMouse() {
        endGesture();
        stopPreview();
        if (GetCapture() == window) ReleaseCapture();
    }

    static LRESULT CALLBACK message(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<Editor*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<Editor*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->window = hwnd;
        }
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        RECT area {};
        GetClientRect(hwnd, &area);
        const auto localX = [&](int x) { return x * width / std::max(1L, area.right); };
        const auto localY = [&](int y) { return y * height / std::max(1L, area.bottom); };
        const int x = localX(GET_X_LPARAM(lParam)), y = localY(GET_Y_LPARAM(lParam));
        switch (msg) {
            case WM_PAINT: self->paint(); return 0;
            case WM_ERASEBKGND: return 1;
            case WM_TIMER:
                for (int id = 0; id < ParamCount; ++id) {
                    if (self->displayed[id] == self->controller.value(id)) continue;
                    self->redraw();
                    break;
                }
                return 0;
            case WM_LBUTTONDOWN: self->mouseDown(x, y); return 0;
            case WM_LBUTTONDBLCLK: {
                const int id = self->continuousAt(x, y);
                if (id >= 0) self->set(id, specs[id].initial);
                else self->mouseDown(x, y);
                return 0;
            }
            case WM_MOUSEMOVE: self->mouseMove(x, y); return 0;
            case WM_LBUTTONUP: self->finishMouse(); return 0;
            case WM_CANCELMODE:
            case WM_CAPTURECHANGED: self->finishMouse(); return 0;
            case WM_MOUSEWHEEL: {
                POINT position {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &position);
                const int px = localX(position.x), py = localY(position.y);
                const double amount = GET_WHEEL_DELTA_WPARAM(wParam) / double(WHEEL_DELTA);
                int id = self->continuousAt(px, py);
                if (genreNumber.contains(px, py)) id = Set;
                if (soundNumber.contains(px, py)) id = Patch;
                for (const auto& menu : menus) if (menu.bounds.contains(px, py)) id = menu.param;
                if (id >= 0) {
                    const double step = divisions(id) > 0 ? 1.0 / divisions(id) : .025;
                    self->set(id, self->controller.value(id) + amount * step);
                    return 0;
                }
                break;
            }
            case WM_NCDESTROY:
                KillTimer(hwnd, 1);
                self->window = nullptr;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
                break;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    std::atomic<uint32> refs {1};
    Controller& controller;
    IPlugFrame* frame = nullptr;
    HWND window = nullptr;
    HWND numberEditor = nullptr;
    WNDPROC numberProcedure = nullptr;
    HFONT numberFont = nullptr;
    int editedNumber = Patch;
    float scale = 1;
    Values displayed = defaults();
    int playingNote = -1, drag = -1, startY = 0;
    double startValue = 0;
    HFONT titleFont = font(36, FW_BOLD);
    HFONT sectionFont = font(19, FW_SEMIBOLD);
    HFONT labelFont = font(11, FW_BOLD);
    HFONT bodyFont = font(13, FW_MEDIUM);
    HFONT smallFont = font(10, FW_SEMIBOLD);
    HFONT readoutFont = font(21, FW_SEMIBOLD);
};

} // namespace

IPlugView* createEditor(Controller& controller) { return new (std::nothrow) Editor(controller); }

} // namespace massa
