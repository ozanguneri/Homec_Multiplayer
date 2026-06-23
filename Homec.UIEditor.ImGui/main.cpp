#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <wincodec.h>
#include <objbase.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "comdlg32.lib")

using Microsoft::WRL::ComPtr;
using json = nlohmann::json;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

struct Color { float r = 1, g = 1, b = 1, a = 1; };
struct Element {
    std::string id, name, type = "Panel", text, anchor = "TopLeft", texture;
    std::string onClickAction = "None", targetScreen, parentId, imageMode = "Stretch", styleCss, textStyleCss;
    float x = 0, y = 0, w = 100, h = 32, fontSize = 14, borderRadius = 0, opacity = 1, imageOpacity = 1, padding = 0;
    bool visible = true, draggableInGame = false;
    int z = 0;
    Color bg{0.10f,0.12f,0.16f,0.85f}, fg{0.20f,0.80f,0.25f,1}, border{0.03f,0.04f,0.06f,1}, textColor{1,1,1,1};
    // Trailing fields keep existing aggregate initializers in this file backward-compatible.
    std::string textAlign, textVerticalAlign;
    float minFontSize = 12, lineHeight = 0;
    float paddingLeft = 0, paddingRight = 0, paddingTop = 0, paddingBottom = 0;
    bool scaleWithParent = false; // Default: text does NOT scale with parent resize.
    bool autoFit = false;          // Shrink fontSize down to minFontSize to fit area.
    bool clip = true;              // Clip text to parent bounds.
};
struct Screen { std::string id, name; bool startsVisible = false, modal = false, pausesGameInput = false; std::vector<Element> elements; };
struct Hotkey { std::string key, action = "ToggleScreen", targetScreen, targetElement; };
struct Layout { int version = 1; std::string defaultScreen = "hud"; float canvasW = 1920, canvasH = 1080; Color canvasBg{1,1,1,1}; std::vector<Screen> screens; std::vector<Hotkey> hotkeys; };

static HWND g_hWnd = nullptr;
static ComPtr<ID3D11Device> g_Device;
static ComPtr<ID3D11DeviceContext> g_Context;
static ComPtr<IDXGISwapChain> g_SwapChain;
static ComPtr<ID3D11RenderTargetView> g_RTV;
static ComPtr<IWICImagingFactory> g_Wic;
static Layout g_Layout;
static std::string g_LayoutPath;
static int g_ScreenIndex = 0;
static int g_ElementIndex = -1;
static int g_HotkeyIndex = -1;
static float g_CanvasZoom = 0.65f;
static ImVec2 g_CanvasPan(20.0f, 20.0f);
static bool g_GamePreview = false;
static int g_GamePreviewSkillPage = 1;
static char g_CssEditorBuffer[8192]{};
static std::string g_CssEditorElementId;
static bool g_OpenCssEditorRequested = false;
static bool g_CssEditorTextMode = false;
static char g_CssPropertyFilter[64]{};
static std::map<std::string, ComPtr<ID3D11ShaderResourceView>> g_TextureCache;

static void NormalizeZOrder(Screen& screen);
static Element MakeExpBoxElement(const std::string& id, int z);
static void AddExpBoxPreset();

static ImU32 ToU32(const Color& c, float opacity = 1.0f) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.r, c.g, c.b, c.a * opacity));
}
static ImVec2 Add(ImVec2 a, ImVec2 b) { return ImVec2(a.x + b.x, a.y + b.y); }
static Color ReadColor(const json& j, Color d) {
    if (!j.is_string()) return d;
    std::string s = j.get<std::string>();
    if (!s.empty() && s[0] == '#') s.erase(0, 1);
    if (s.size() != 8 && s.size() != 6) return d;
    auto hb = [&](size_t i) { return (float)std::stoi(s.substr(i, 2), nullptr, 16) / 255.0f; };
    if (s.size() == 8) return { hb(2), hb(4), hb(6), hb(0) };
    return { hb(0), hb(2), hb(4), 1.0f };
}
static std::string WriteColor(const Color& c) {
    char b[16];
    sprintf_s(b, "#%02X%02X%02X%02X", (int)(std::clamp(c.a,0.f,1.f)*255), (int)(std::clamp(c.r,0.f,1.f)*255), (int)(std::clamp(c.g,0.f,1.f)*255), (int)(std::clamp(c.b,0.f,1.f)*255));
    return b;
}
static std::string WriteCssColor(const Color& c) {
    char b[16];
    sprintf_s(b, "#%02X%02X%02X", (int)(std::clamp(c.r,0.f,1.f)*255), (int)(std::clamp(c.g,0.f,1.f)*255), (int)(std::clamp(c.b,0.f,1.f)*255));
    return b;
}
static std::string Trim(std::string s) {
    while (!s.empty() && std::isspace((unsigned char)s.front())) s.erase(s.begin());
    while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
    return s;
}
static std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}
static int ReadCssInt(const std::string& css, const std::string& property, int fallback) {
    std::string lowerCss = Lower(css);
    std::string lowerProperty = Lower(property);
    size_t pos = lowerCss.find(lowerProperty);
    if (pos == std::string::npos) return fallback;
    pos = lowerCss.find(':', pos + lowerProperty.size());
    if (pos == std::string::npos) return fallback;
    return std::atoi(lowerCss.c_str() + pos + 1);
}
static std::string ReadCssValue(const std::string& css, const std::string& property) {
    std::string lowerCss = Lower(css);
    std::string lowerProperty = Lower(property);
    size_t pos = lowerCss.rfind(lowerProperty);
    if (pos == std::string::npos) return {};
    pos = lowerCss.find(':', pos + lowerProperty.size());
    if (pos == std::string::npos) return {};
    size_t end = css.find(';', pos + 1);
    if (end == std::string::npos) end = css.find('\n', pos + 1);
    return Trim(css.substr(pos + 1, end == std::string::npos ? std::string::npos : end - pos - 1));
}
static float ReadCssFloatValue(const std::string& css, const std::string& property, float fallback) {
    std::string value = ReadCssValue(css, property);
    if (value.empty()) return fallback;
    char* end = nullptr;
    const float parsed = std::strtof(value.c_str(), &end);
    return end != value.c_str() ? parsed : fallback;
}
static bool CssValueIsPercent(const std::string& value) {
    return value.find('%') != std::string::npos;
}
static bool CssHasProperty(const std::string& css, const std::string& property) {
    return Lower(css).find(Lower(property)) != std::string::npos;
}
static bool ReadCssBool(const std::string& css, const std::string& property, bool fallback) {
    std::string lowerCss = Lower(css);
    std::string lowerProperty = Lower(property);
    size_t pos = lowerCss.find(lowerProperty);
    if (pos == std::string::npos) return fallback;
    pos = lowerCss.find(':', pos + lowerProperty.size());
    if (pos == std::string::npos) return fallback;
    std::string value = lowerCss.substr(pos + 1, 16);
    return value.find("true") != std::string::npos || value.find("yes") != std::string::npos || value.find("1") != std::string::npos;
}
static void SetCssInt(std::string& css, const std::string& property, int value) {
    std::string lowerCss = Lower(css);
    std::string lowerProperty = Lower(property);
    size_t pos = lowerCss.find(lowerProperty);
    std::string line = property + ": " + std::to_string(value) + ";";
    if (pos == std::string::npos) {
        if (!css.empty() && css.back() != '\n') css += "\n";
        css += line;
        return;
    }
    size_t end = css.find(';', pos);
    if (end == std::string::npos) end = css.find('\n', pos);
    if (end == std::string::npos) end = css.size();
    else ++end;
    css.replace(pos, end - pos, line);
}
static void SetCssBool(std::string& css, const std::string& property, bool value) {
    std::string lowerCss = Lower(css);
    std::string lowerProperty = Lower(property);
    size_t pos = lowerCss.find(lowerProperty);
    std::string line = property + std::string(": ") + (value ? "true;" : "false;");
    if (pos == std::string::npos) {
        if (!css.empty() && css.back() != '\n') css += "\n";
        css += line;
        return;
    }
    size_t end = css.find(';', pos);
    if (end == std::string::npos) end = css.find('\n', pos);
    if (end == std::string::npos) end = css.size();
    else ++end;
    css.replace(pos, end - pos, line);
}
static bool TryParseFloat(const std::string& value, float& out) {
    char* end = nullptr;
    out = std::strtof(value.c_str(), &end);
    return end != value.c_str();
}
static bool TryParseCssColor(std::string value, Color& out) {
    value = Lower(Trim(value));
    size_t important = value.find("!important");
    if (important != std::string::npos) value = Trim(value.substr(0, important));
    if (value == "transparent") { out = {0,0,0,0}; return true; }
    if (value == "black") { out = {0,0,0,1}; return true; }
    if (value == "white") { out = {1,1,1,1}; return true; }
    if (value == "red") { out = {1,0,0,1}; return true; }
    if (value == "green") { out = {0,0.5f,0,1}; return true; }
    if (value == "blue") { out = {0,0,1,1}; return true; }
    if (value == "yellow") { out = {1,1,0,1}; return true; }
    if (value.empty() || value[0] != '#') return false;
    value.erase(0, 1);
    if (value.size() == 3) {
        value = { value[0], value[0], value[1], value[1], value[2], value[2] };
    }
    if (value.size() != 6 && value.size() != 8) return false;
    auto hb = [&](size_t i) { return (float)std::stoi(value.substr(i, 2), nullptr, 16) / 255.0f; };
    out.r = hb(0); out.g = hb(2); out.b = hb(4); out.a = value.size() == 8 ? hb(6) : 1.0f;
    return true;
}
static std::string CssFromElement(const Element& e) {
    std::ostringstream css;
    css << "left: " << e.x << "px;\n";
    css << "top: " << e.y << "px;\n";
    css << "width: " << e.w << "px;\n";
    css << "height: " << e.h << "px;\n";
    css << "z-index: " << e.z << ";\n";
    css << "background-color: " << WriteCssColor(e.bg) << ";\n";
    css << "color: " << WriteCssColor(e.textColor) << ";\n";
    css << "border-color: " << WriteCssColor(e.border) << ";\n";
    css << "border-radius: " << e.borderRadius << "px;\n";
    css << "font-size: " << e.fontSize << "px;\n";
    css << "opacity: " << e.opacity << ";\n";
    css << "image-opacity: " << e.imageOpacity << ";\n";
    css << "padding: " << e.padding << "px;\n";
    css << "image-mode: " << e.imageMode << ";\n";
    if (!e.texture.empty()) css << "texture: " << e.texture << ";\n";
    if (e.type == "SkillBar") {
        css << "skill-pages: " << std::clamp(ReadCssInt(e.styleCss, "skill-pages", 8), 1, 8) << ";\n";
        css << "page-indicator-left: " << ReadCssInt(e.styleCss, "page-indicator-left", 126) << "px;\n";
        css << "page-indicator-top: " << ReadCssInt(e.styleCss, "page-indicator-top", 172) << "px;\n";
        css << "page-indicator-width: " << ReadCssInt(e.styleCss, "page-indicator-width", 350) << "px;\n";
        css << "page-indicator-height: " << ReadCssInt(e.styleCss, "page-indicator-height", 82) << "px;\n";
        css << "dynamic-text-left: " << ReadCssInt(e.styleCss, "dynamic-text-left", 816) << "px;\n";
        css << "dynamic-text-top: " << ReadCssInt(e.styleCss, "dynamic-text-top", 181) << "px;\n";
        css << "dynamic-text-width: " << ReadCssInt(e.styleCss, "dynamic-text-width", 470) << "px;\n";
        css << "dynamic-text-height: " << ReadCssInt(e.styleCss, "dynamic-text-height", 82) << "px;\n";
    }
    return css.str();
}
static std::string TextCssFromElement(const Element& e) {
    std::ostringstream css;
    css << "font-size: " << e.fontSize << "px;\n";
    css << "color: " << WriteCssColor(e.textColor) << ";\n";
    css << "padding: " << e.padding << "px;\n";
    css << "text-left: " << e.padding << "px;\n";
    css << "text-top: " << e.padding * 0.75f << "px;\n";
    return css.str();
}
static std::string ExtractCssDeclarations(std::string css) {
    for (size_t pos = css.find("/*"); pos != std::string::npos; pos = css.find("/*", pos)) {
        size_t end = css.find("*/", pos + 2);
        css.erase(pos, end == std::string::npos ? std::string::npos : end - pos + 2);
    }
    std::string out;
    size_t pos = 0;
    while (true) {
        size_t open = css.find('{', pos);
        if (open == std::string::npos) break;
        size_t close = css.find('}', open + 1);
        if (close == std::string::npos) break;
        out += css.substr(open + 1, close - open - 1);
        out += "\n";
        pos = close + 1;
    }
    return out.empty() ? css : out;
}
static int ApplyCssToElement(Element& e, const std::string& rawCss) {
    std::string css = ExtractCssDeclarations(rawCss);
    std::replace(css.begin(), css.end(), '\n', ';');
    std::replace(css.begin(), css.end(), '\r', ';');
    std::stringstream ss(css);
    std::string declaration;
    int applied = 0;
    while (std::getline(ss, declaration, ';')) {
        size_t colon = declaration.find(':');
        if (colon == std::string::npos) continue;
        std::string prop = Lower(Trim(declaration.substr(0, colon)));
        std::string value = Trim(declaration.substr(colon + 1));
        float f = 0.0f;
        Color color;
        if ((prop == "left" || prop == "x") && TryParseFloat(value, f)) { e.x = f; ++applied; }
        else if ((prop == "top" || prop == "y") && TryParseFloat(value, f)) { e.y = f; ++applied; }
        else if (prop == "width" && !CssValueIsPercent(value) && TryParseFloat(value, f)) { e.w = std::max(1.0f, f); ++applied; }
        else if (prop == "height" && !CssValueIsPercent(value) && TryParseFloat(value, f)) { e.h = std::max(1.0f, f); ++applied; }
        else if (prop == "z-index" && TryParseFloat(value, f)) { e.z = (int)f; ++applied; }
        else if (prop == "font-size" && TryParseFloat(value, f)) { e.fontSize = std::clamp(f, 6.0f, 96.0f); ++applied; }
        else if (prop == "border-radius" && TryParseFloat(value, f)) { e.borderRadius = std::max(0.0f, f); ++applied; }
        else if (prop == "padding" && TryParseFloat(value, f)) { e.padding = std::max(0.0f, f); ++applied; }
        else if (prop == "opacity" && TryParseFloat(value, f)) { e.opacity = std::clamp(f, 0.0f, 1.0f); ++applied; }
        else if (prop == "image-opacity" && TryParseFloat(value, f)) { e.imageOpacity = std::clamp(f, 0.0f, 1.0f); ++applied; }
        else if ((prop == "background" || prop == "background-color") && TryParseCssColor(value, color)) { e.bg = color; ++applied; }
        else if ((prop == "foreground" || prop == "foreground-color") && TryParseCssColor(value, color)) { e.fg = color; ++applied; }
        else if ((prop == "color" || prop == "text-color") && TryParseCssColor(value, color)) { e.textColor = color; ++applied; }
        else if (prop == "border-color" && TryParseCssColor(value, color)) { e.border = color; ++applied; }
        else if (prop == "image-mode") { e.imageMode = value; ++applied; }
        else if (prop == "texture" || prop == "background-image") { e.texture = value; ++applied; }
        else if (prop == "skill-pages" || prop == "skill-page" || prop == "skill-slot" || prop == "page-indicator-left" || prop == "page-indicator-top" || prop == "page-indicator-width" || prop == "page-indicator-height" || prop == "dynamic-text-left" || prop == "dynamic-text-top" || prop == "dynamic-text-width" || prop == "dynamic-text-height") { ++applied; }
        else if (prop == "display") { e.visible = Lower(value) != "none"; ++applied; }
    }
    return applied;
}
static int ApplyTextCssToElement(Element& e, const std::string& rawCss) {
    std::string css = ExtractCssDeclarations(rawCss);
    std::replace(css.begin(), css.end(), '\n', ';');
    std::replace(css.begin(), css.end(), '\r', ';');
    std::stringstream ss(css);
    std::string declaration;
    int applied = 0;
    while (std::getline(ss, declaration, ';')) {
        size_t colon = declaration.find(':');
        if (colon == std::string::npos) continue;
        std::string prop = Lower(Trim(declaration.substr(0, colon)));
        std::string value = Trim(declaration.substr(colon + 1));
        float f = 0.0f;
        Color color;
        if (prop == "font-size" && TryParseFloat(value, f)) { e.fontSize = std::clamp(f, 6.0f, 96.0f); ++applied; }
        else if (prop == "padding" && TryParseFloat(value, f)) { e.padding = std::max(0.0f, f); ++applied; }
        else if ((prop == "color" || prop == "text-color") && TryParseCssColor(value, color)) { e.textColor = color; ++applied; }
        else if (prop == "left" || prop == "top" || prop == "text-left" || prop == "text-top" || prop == "transform" || prop == "position" || prop == "font-family" || prop == "letter-spacing" || prop == "text-shadow" || prop == "pointer-events") { ++applied; }
    }
    return applied;
}
static void AppendCssSnippet(const char* snippet) {
    strncat_s(g_CssEditorBuffer, "\n", _TRUNCATE);
    strncat_s(g_CssEditorBuffer, snippet, _TRUNCATE);
}
static std::string NormalizePath(std::string s) { std::replace(s.begin(), s.end(), '/', '\\'); return s; }
static bool PathExists(const std::string& path) {
    return !path.empty() && GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}
static std::string ParentDir(std::string path) {
    path = NormalizePath(path);
    while (!path.empty() && (path.back() == '\\' || path.back() == '/')) path.pop_back();
    const size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}
static std::string FindRepoRootFrom(std::string start) {
    start = NormalizePath(start);
    for (int i = 0; i < 8 && !start.empty(); ++i) {
        if (PathExists(start + "\\Homec.Renderer\\assets\\UI\\game_ui_layout.json")) return start;
        start = ParentDir(start);
    }
    return {};
}
static std::string ExeDir() {
    char path[MAX_PATH]{};
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    return ParentDir(path);
}
static std::string CurrentDir() {
    char path[MAX_PATH]{};
    GetCurrentDirectoryA(MAX_PATH, path);
    return path;
}
static std::string RootDir() {
    static std::string root;
    if (!root.empty()) return root;
    root = FindRepoRootFrom(CurrentDir());
    if (root.empty()) root = FindRepoRootFrom(ExeDir());
    if (root.empty()) root = "C:\\Projects\\Homec";
    return root;
}
static std::string AssetRoot() { return RootDir() + "\\Homec.Renderer\\assets"; }
static std::string DefaultLayoutPath() { return AssetRoot() + "\\UI\\game_ui_layout.json"; }
static std::string ResolveTexture(const std::string& t) {
    if (t.empty()) return {};
    std::string p = NormalizePath(t);
    if (p.size() > 2 && p[1] == ':') return p;
    std::string a = AssetRoot() + "\\" + p;
    if (GetFileAttributesA(a.c_str()) != INVALID_FILE_ATTRIBUTES) return a;
    return AssetRoot() + "\\UI\\" + p;
}
static std::string ToAssetRelative(const std::string& abs) {
    std::string root = NormalizePath(AssetRoot()) + "\\";
    std::string p = NormalizePath(abs);
    if (_strnicmp(p.c_str(), root.c_str(), root.size()) == 0) {
        std::string rel = p.substr(root.size());
        std::replace(rel.begin(), rel.end(), '\\', '/');
        return rel;
    }
    return abs;
}
static bool InputTextStr(const char* label, std::string& value) {
    ImGui::PushID(&value);
    char buf[2048]{};
    strncpy_s(buf, value.c_str(), _TRUNCATE);
    const bool changed = ImGui::InputText(label, buf, sizeof(buf));
    if (changed) value = buf;
    ImGui::PopID();
    return changed;
}
static std::string OpenImageDialog() {
    char file[MAX_PATH]{};
    OPENFILENAMEA ofn{ sizeof(ofn) };
    ofn.hwndOwner = g_hWnd;
    ofn.lpstrFilter = "Images\0*.png;*.jpg;*.jpeg;*.bmp\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrInitialDir = (AssetRoot() + "\\UI").c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    return GetOpenFileNameA(&ofn) ? ToAssetRelative(file) : "";
}
static std::string SaveLayoutDialog() {
    char file[MAX_PATH]{};
    strncpy_s(file, g_LayoutPath.c_str(), _TRUNCATE);
    OPENFILENAMEA ofn{ sizeof(ofn) };
    ofn.hwndOwner = g_hWnd;
    ofn.lpstrFilter = "JSON\0*.json\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    return GetSaveFileNameA(&ofn) ? file : "";
}
static std::string OpenLayoutDialog() {
    char file[MAX_PATH]{};
    strncpy_s(file, g_LayoutPath.c_str(), _TRUNCATE);
    OPENFILENAMEA ofn{ sizeof(ofn) };
    ofn.hwndOwner = g_hWnd;
    ofn.lpstrFilter = "JSON\0*.json\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    return GetOpenFileNameA(&ofn) ? file : "";
}

static Element ReadElement(const json& j) {
Element e;
auto rs = [&](const char* k, std::string d) { return j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : d; };
auto rf = [&](const char* k, float d) { return j.contains(k) && j[k].is_number() ? j[k].get<float>() : d; };
auto rb = [&](const char* k, bool d) { return j.contains(k) && j[k].is_boolean() ? j[k].get<bool>() : d; };
auto ri = [&](const char* k, int d) { return j.contains(k) && j[k].is_number() ? j[k].get<int>() : d; };
e.id = rs("id", e.id); e.name = rs("name", e.name); e.type = rs("type", e.type);
if (j.contains("text")) {
    const auto& tj = j["text"];
    if (tj.is_string()) {
        e.text = tj.get<std::string>();
    } else if (tj.is_object()) {
        // Rich text descriptor: { value, fontSize, minFontSize, lineHeight, align, verticalAlign,
        //                        paddingLeft/Right/Top/Bottom, scaleWithParent, autoFit, clip }
        if (tj.contains("value") && tj["value"].is_string()) e.text = tj["value"].get<std::string>();
        else if (tj.contains("key") && tj["key"].is_string()) e.text = tj["key"].get<std::string>();
        if (tj.contains("fontSize") && tj["fontSize"].is_number()) e.fontSize = tj["fontSize"].get<float>();
        if (tj.contains("minFontSize") && tj["minFontSize"].is_number()) e.minFontSize = tj["minFontSize"].get<float>();
        if (tj.contains("lineHeight") && tj["lineHeight"].is_number()) e.lineHeight = tj["lineHeight"].get<float>();
        if (tj.contains("align") && tj["align"].is_string()) e.textAlign = tj["align"].get<std::string>();
        if (tj.contains("verticalAlign") && tj["verticalAlign"].is_string()) e.textVerticalAlign = tj["verticalAlign"].get<std::string>();
        if (tj.contains("paddingLeft") && tj["paddingLeft"].is_number()) e.paddingLeft = tj["paddingLeft"].get<float>();
        if (tj.contains("paddingRight") && tj["paddingRight"].is_number()) e.paddingRight = tj["paddingRight"].get<float>();
        if (tj.contains("paddingTop") && tj["paddingTop"].is_number()) e.paddingTop = tj["paddingTop"].get<float>();
        if (tj.contains("paddingBottom") && tj["paddingBottom"].is_number()) e.paddingBottom = tj["paddingBottom"].get<float>();
        if (tj.contains("scaleWithParent") && tj["scaleWithParent"].is_boolean()) e.scaleWithParent = tj["scaleWithParent"].get<bool>();
        if (tj.contains("autoFit") && tj["autoFit"].is_boolean()) e.autoFit = tj["autoFit"].get<bool>();
        if (tj.contains("clip") && tj["clip"].is_boolean()) e.clip = tj["clip"].get<bool>();
    }
}
    e.anchor = rs("anchor", e.anchor); e.texture = rs("texture", e.texture); e.onClickAction = rs("onClickAction", e.onClickAction); e.targetScreen = rs("targetScreen", e.targetScreen); e.parentId = rs("parentId", e.parentId);
    if (e.parentId.empty() && (e.type=="SkillSlot" || e.type=="SkillPageButton" || e.type=="SkillPageChanger" || e.type=="SkillButton")) e.parentId = e.targetScreen;
    e.imageMode = rs("imageMode", e.imageMode); e.styleCss = rs("styleCss", e.styleCss); e.textStyleCss = rs("textStyleCss", e.textStyleCss);
    e.x = rf("x", e.x); e.y = rf("y", e.y); e.w = rf("width", e.w); e.h = rf("height", e.h); e.fontSize = rf("fontSize", e.fontSize);
    e.borderRadius = rf("borderRadius", e.borderRadius); e.opacity = rf("opacity", e.opacity); e.imageOpacity = rf("imageOpacity", e.imageOpacity); e.padding = rf("padding", e.padding);
    e.visible = rb("visible", e.visible); e.draggableInGame = rb("draggableInGame", e.draggableInGame); e.z = ri("zIndex", e.z);
    e.scaleWithParent = rb("scaleWithParent", e.scaleWithParent);
    e.autoFit = rb("autoFit", e.autoFit);
    e.clip = rb("clip", e.clip);
    e.minFontSize = rf("minFontSize", e.minFontSize);
    e.lineHeight = rf("lineHeight", e.lineHeight);
    e.textAlign = rs("textAlign", e.textAlign);
    e.textVerticalAlign = rs("textVerticalAlign", e.textVerticalAlign);
    e.paddingLeft = rf("paddingLeft", e.paddingLeft);
    e.paddingRight = rf("paddingRight", e.paddingRight);
    e.paddingTop = rf("paddingTop", e.paddingTop);
    e.paddingBottom = rf("paddingBottom", e.paddingBottom);
    if (j.contains("backgroundColor")) e.bg = ReadColor(j["backgroundColor"], e.bg);
    if (j.contains("foregroundColor")) e.fg = ReadColor(j["foregroundColor"], e.fg);
    if (j.contains("borderColor")) e.border = ReadColor(j["borderColor"], e.border);
    if (j.contains("textColor")) e.textColor = ReadColor(j["textColor"], e.textColor);
    ApplyCssToElement(e, e.styleCss);
    ApplyTextCssToElement(e, e.textStyleCss);
    return e;
}
static json WriteElement(const Element& e) {
    return json{
        {"id",e.id},{"name",e.name},{"type",e.type},{"x",e.x},{"y",e.y},{"width",e.w},{"height",e.h},{"anchor",e.anchor},{"zIndex",e.z},
        {"text",e.text},{"texture",e.texture},{"onClickAction",e.onClickAction},{"targetScreen",e.targetScreen},{"parentId",e.parentId},{"fontSize",e.fontSize},
        {"borderRadius",e.borderRadius},{"opacity",e.opacity},{"imageOpacity",e.imageOpacity},{"imageMode",e.imageMode},{"padding",e.padding},{"styleCss",e.styleCss},{"textStyleCss",e.textStyleCss},
        {"backgroundColor",WriteColor(e.bg)},{"foregroundColor",WriteColor(e.fg)},{"borderColor",WriteColor(e.border)},{"textColor",WriteColor(e.textColor)},{"visible",e.visible},{"draggableInGame",e.draggableInGame},
        {"scaleWithParent",e.scaleWithParent},{"autoFit",e.autoFit},{"clip",e.clip},{"minFontSize",e.minFontSize},{"lineHeight",e.lineHeight},
        {"textAlign",e.textAlign},{"textVerticalAlign",e.textVerticalAlign},
        {"paddingLeft",e.paddingLeft},{"paddingRight",e.paddingRight},{"paddingTop",e.paddingTop},{"paddingBottom",e.paddingBottom}
    };
}
static void NewLayout() {
    g_Layout = {};
    g_Layout.screens = {
        {"hud","Default HUD",true,false,false,{}},
        {"options","Options Menu",false,true,true,{}},
        {"skills","Skill Window",false,false,false,{}},
        {"inventory","Inventory",false,false,false,{}}
    };
    g_Layout.hotkeys = { {"Escape","ToggleScreen","options"}, {"K","ToggleScreen","skills"}, {"I","ToggleScreen","inventory"} };
    g_Layout.screens[0].elements.push_back({"health_bar","Health Bar","HealthBar","HP","TopLeft","", "None","","", "Stretch","","",40,32,320,28,14,8,1,1,0,true,false,0,{0.12f,0.12f,0.15f,.9f},{.88f,.1f,.22f,1},{.05f,.05f,.07f,1},{1,1,1,1}});
    g_Layout.screens[0].elements.push_back(MakeExpBoxElement("exp_box", 1));
    g_Layout.screens[0].elements.push_back({"skill_bar","Skill Bar","SkillBar","","BottomLeft","UI/Panels/skill_bar.png", "None","","", "Stretch","skill-pages: 8;\npage-indicator-left: 126px;\npage-indicator-top: 172px;\npage-indicator-width: 350px;\npage-indicator-height: 82px;\ndynamic-text-left: 816px;\ndynamic-text-top: 181px;\ndynamic-text-width: 470px;\ndynamic-text-height: 82px;","",448,792,1024,256,34,0,1,1,0,true,false,1,{0.05f,0.08f,0.04f,.82f},{.20f,.80f,.25f,1},{0,0,0,0},{0.86f,0.92f,0.72f,0.78f}});
}
static bool LoadLayout(const std::string& path) {
    std::ifstream f(path); if (!f.is_open()) return false;
    json j = json::parse(f, nullptr, false); if (j.is_discarded()) return false;
    g_Layout = {};
    g_Layout.version = j.value("version", 1);
    g_Layout.defaultScreen = j.value("defaultScreen", std::string("hud"));
    if (j.contains("canvas")) { auto& c = j["canvas"]; g_Layout.canvasW = c.value("width", 1920.f); g_Layout.canvasH = c.value("height", 1080.f); if (c.contains("backgroundColor")) g_Layout.canvasBg = ReadColor(c["backgroundColor"], g_Layout.canvasBg); }
    if (j.contains("hotkeys")) for (auto& h : j["hotkeys"]) g_Layout.hotkeys.push_back({ h.value("key",""), h.value("action","ToggleScreen"), h.value("targetScreen",""), h.value("targetElement","") });
    if (j.contains("screens")) for (auto& s : j["screens"]) {
        Screen sc; sc.id=s.value("id",""); sc.name=s.value("name",sc.id); sc.startsVisible=s.value("startsVisible",false); sc.modal=s.value("modal",false); sc.pausesGameInput=s.value("pausesGameInput",false);
        if (s.contains("elements")) for (auto& e : s["elements"]) sc.elements.push_back(ReadElement(e));
        g_Layout.screens.push_back(sc);
    }
    if (g_Layout.screens.empty()) NewLayout();
    g_LayoutPath = path; g_ScreenIndex = 0; g_ElementIndex = -1; return true;
}
static void SaveLayout(const std::string& path) {
    json j; j["version"] = g_Layout.version; j["defaultScreen"] = g_Layout.defaultScreen; j["canvas"] = {{"width",g_Layout.canvasW},{"height",g_Layout.canvasH},{"backgroundColor",WriteColor(g_Layout.canvasBg)}};
    j["hotkeys"] = json::array(); for (auto& h : g_Layout.hotkeys) j["hotkeys"].push_back({{"key",h.key},{"action",h.action},{"targetScreen",h.targetScreen},{"targetElement",h.targetElement}});
    j["screens"] = json::array(); for (auto& s : g_Layout.screens) { json sj={{"id",s.id},{"name",s.name},{"startsVisible",s.startsVisible},{"modal",s.modal},{"pausesGameInput",s.pausesGameInput}}; sj["elements"]=json::array(); for (auto& e:s.elements) sj["elements"].push_back(WriteElement(e)); j["screens"].push_back(sj); }
    std::ofstream f(path); if (f.is_open()) f << j.dump(2); g_LayoutPath = path;
}

static bool LoadTexture(const std::string& texture, ID3D11ShaderResourceView** out) {
    *out = nullptr;
    std::string path = ResolveTexture(texture);
    if (path.empty()) return false;
    if (auto it = g_TextureCache.find(path); it != g_TextureCache.end()) { *out = it->second.Get(); if (*out) (*out)->AddRef(); return *out != nullptr; }
    if (!g_Wic) CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_Wic));
    if (!g_Wic) return false;
    std::wstring w(path.begin(), path.end());
    ComPtr<IWICBitmapDecoder> dec; if (FAILED(g_Wic->CreateDecoderFromFilename(w.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec))) return false;
    ComPtr<IWICBitmapFrameDecode> frame; if (FAILED(dec->GetFrame(0, &frame))) return false;
    ComPtr<IWICFormatConverter> conv; if (FAILED(g_Wic->CreateFormatConverter(&conv))) return false;
    if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    UINT wdt=0,hgt=0; conv->GetSize(&wdt,&hgt); std::vector<uint8_t> pixels((size_t)wdt*hgt*4);
    if (FAILED(conv->CopyPixels(nullptr, wdt*4, (UINT)pixels.size(), pixels.data()))) return false;
    D3D11_TEXTURE2D_DESC td{}; td.Width=wdt; td.Height=hgt; td.MipLevels=1; td.ArraySize=1; td.Format=DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count=1; td.Usage=D3D11_USAGE_DEFAULT; td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd{ pixels.data(), wdt*4, 0 };
    ComPtr<ID3D11Texture2D> tex; if (FAILED(g_Device->CreateTexture2D(&td, &sd, &tex))) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC vd{}; vd.Format=td.Format; vd.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D; vd.Texture2D.MipLevels=1;
    ComPtr<ID3D11ShaderResourceView> srv; if (FAILED(g_Device->CreateShaderResourceView(tex.Get(), &vd, &srv))) return false;
    g_TextureCache[path] = srv; *out = srv.Detach(); return true;
}

static bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd{}; sd.BufferCount=2; sd.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow=hWnd; sd.SampleDesc.Count=1; sd.Windowed=TRUE; sd.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
    UINT flags = 0; D3D_FEATURE_LEVEL fl;
    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,flags,nullptr,0,D3D11_SDK_VERSION,&sd,&g_SwapChain,&g_Device,&fl,&g_Context))) return false;
    ComPtr<ID3D11Texture2D> back; g_SwapChain->GetBuffer(0, IID_PPV_ARGS(&back)); g_Device->CreateRenderTargetView(back.Get(), nullptr, &g_RTV); return true;
}
static void CleanupDeviceD3D(){
    if (g_Context) {
        g_Context->ClearState();
        g_Context->Flush();
    }
    g_TextureCache.clear();
    g_RTV.Reset();
    g_SwapChain.Reset();
    g_Context.Reset();
    g_Device.Reset();
    g_Wic.Reset();
}
static void Resize(UINT w, UINT h){ if(!g_Device) return; g_RTV.Reset(); g_SwapChain->ResizeBuffers(0,w,h,DXGI_FORMAT_UNKNOWN,0); ComPtr<ID3D11Texture2D> back; g_SwapChain->GetBuffer(0,IID_PPV_ARGS(&back)); g_Device->CreateRenderTargetView(back.Get(),nullptr,&g_RTV); }
static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd,msg,wParam,lParam)) return true;
    switch(msg){ case WM_SIZE: if(wParam!=SIZE_MINIMIZED) Resize(LOWORD(lParam),HIWORD(lParam)); return 0; case WM_DESTROY: if(hWnd==g_hWnd) g_hWnd=nullptr; PostQuitMessage(0); return 0; } return DefWindowProc(hWnd,msg,wParam,lParam);
}
static void Style() {
    ImGuiStyle& s=ImGui::GetStyle(); s.WindowRounding=6; s.ChildRounding=4; s.FrameRounding=4; s.GrabRounding=4; s.TabRounding=4; s.WindowPadding=ImVec2(10,10); s.FramePadding=ImVec2(8,4);
    auto* c=s.Colors; c[ImGuiCol_WindowBg]=ImVec4(.10f,.11f,.13f,1); c[ImGuiCol_ChildBg]=ImVec4(.12f,.13f,.15f,1); c[ImGuiCol_Button]=ImVec4(.15f,.17f,.20f,1); c[ImGuiCol_ButtonHovered]=ImVec4(.22f,.32f,.52f,1); c[ImGuiCol_Header]=ImVec4(.17f,.19f,.23f,1); c[ImGuiCol_FrameBg]=ImVec4(.13f,.14f,.17f,1);
}

static void AddElement(const char* type) {
    if (g_ScreenIndex < 0 || g_ScreenIndex >= (int)g_Layout.screens.size()) return;
    Element e; e.type=type; e.name=type; e.id=std::string(type)+"_"+std::to_string(GetTickCount()); e.text=type; e.x=80; e.y=80; e.z=(int)g_Layout.screens[g_ScreenIndex].elements.size();
    if (e.type=="HealthBar") { e.w=320; e.h=28; e.text="HP"; e.fg={.88f,.1f,.22f,1}; }
    else if (e.type=="ProgressBar") { e.w=340; e.h=26; e.text="Progress"; e.fontSize=12; e.borderRadius=10; e.padding=10; e.bg={0.08f,0.06f,0.04f,0.90f}; e.fg={0.73f,0.58f,0.19f,1}; e.border={0.40f,0.30f,0.14f,0.95f}; e.textColor={0.96f,0.90f,0.78f,1}; e.textStyleCss="font-size: 12px;\nleft: 12px;\ntop: 5px;\ncolor: #F5E6C8;\ntext-shadow: 0 0 2px #000, 1px 1px 2px #000;"; }
    else if (e.type=="SkillBar") { e.x=448; e.y=792; e.w=1024; e.h=256; e.fontSize=34; e.text=""; e.texture="UI/Panels/skill_bar.png"; e.styleCss="skill-pages: 8;\npage-indicator-left: 126px;\npage-indicator-top: 172px;\npage-indicator-width: 350px;\npage-indicator-height: 82px;\ndynamic-text-left: 816px;\ndynamic-text-top: 181px;\ndynamic-text-width: 470px;\ndynamic-text-height: 82px;"; e.borderRadius=0; e.bg={0.05f,0.08f,0.04f,0.82f}; e.border={0,0,0,0}; e.textColor={0.86f,0.92f,0.72f,0.78f}; }
    else if (e.type=="SkillSlot") { e.w=78; e.h=54; e.text=""; e.styleCss="skill-slot: 1;"; e.onClickAction="UseSkill"; e.parentId="skill_bar"; e.fontSize=18; e.padding=8; e.bg={0.03f,0.04f,0.03f,0.35f}; e.border={0.83f,0.67f,0.27f,0.65f}; e.textColor={0.86f,0.84f,0.70f,0.42f}; }
    else if (e.type=="SkillPageButton" || e.type=="SkillPageChanger") { e.w=34; e.h=26; e.text=""; e.styleCss="skill-page: 1;"; e.onClickAction="SetSkillPage"; e.parentId="skill_bar"; e.fontSize=14; e.padding=8; e.bg={0.05f,0.07f,0.04f,0.42f}; e.border={0.83f,0.67f,0.27f,0.75f}; e.textColor={0.86f,0.92f,0.72f,0.86f}; }
    else if (e.type=="OptionsPanel" || e.type=="Panel") { e.w=500; e.h=360; e.borderRadius=18; }
    else if (e.type=="Button") { e.w=180; e.h=44; }
    else if (e.type=="Label") { e.w=180; e.h=32; e.bg.a=0; }
    else if (e.type=="InputBox") { e.w=520; e.h=28; e.text="Type message..."; e.fontSize=14; e.padding=8; e.borderRadius=2; e.bg={0.02f,0.02f,0.02f,0.72f}; e.border={0.82f,0.68f,0.34f,0.72f}; e.textColor={0.82f,0.86f,0.78f,0.72f}; e.styleCss="input-mode: chat;\nmax-length: 160;"; e.textStyleCss="font-size: 14;\nleft: 8px;\ntop: 6px;\ncolor: #D1DBB8B8;"; }
    else if (e.type=="Minimap") { e.w=180; e.h=180; e.text=""; e.texture="Maps/HomeTown/HomeTown Colormap only 1025.png"; e.borderRadius=0; e.bg={0.02f,0.03f,0.03f,0.92f}; e.border={0.76f,0.60f,0.24f,0.95f}; e.textColor={0.86f,0.96f,0.72f,0.88f}; e.styleCss="map-world-left: -300;\nmap-world-top: -300;\nmap-world-width: 600;\nmap-world-height: 600;\nminimap-world-size: 160;"; }
    g_Layout.screens[g_ScreenIndex].elements.push_back(e); g_ElementIndex=(int)g_Layout.screens[g_ScreenIndex].elements.size()-1;
}

static Element MakeExpBoxElement(const std::string& id, int z) {
    Element e;
    e.id = id;
    e.name = "EXP Box";
    e.type = "ProgressBar";
    e.text = "EXP 12,450 / 18,000";
    e.anchor = "TopLeft";
    e.x = 40.0f;
    e.y = 68.0f;
    e.w = 360.0f;
    e.h = 26.0f;
    e.fontSize = 12.0f;
    e.borderRadius = 10.0f;
    e.opacity = 1.0f;
    e.imageOpacity = 1.0f;
    e.padding = 10.0f;
    e.visible = true;
    e.draggableInGame = false;
    e.z = z;
    e.bg = {0.08f,0.06f,0.04f,0.92f};
    e.fg = {0.84f,0.66f,0.20f,1.0f};
    e.border = {0.43f,0.31f,0.13f,0.95f};
    e.textColor = {0.96f,0.90f,0.78f,1.0f};
    e.textStyleCss =
        "font-size: 12px;\n"
        "left: 12px;\n"
        "top: 5px;\n"
        "color: #F5E6C8;\n"
        "text-shadow:\n"
        "    0 0 2px #000,\n"
        "    1px 1px 2px #000;\n";
    return e;
}

static void AddExpBoxPreset() {
    if (g_ScreenIndex < 0 || g_ScreenIndex >= (int)g_Layout.screens.size()) return;
    auto& elements = g_Layout.screens[g_ScreenIndex].elements;
    const std::string id = "exp_box_" + std::to_string(GetTickCount());
    elements.push_back(MakeExpBoxElement(id, static_cast<int>(elements.size())));
    g_ElementIndex = static_cast<int>(elements.size()) - 1;
}

static void CreateSkillBarControls(Element& bar) {
    if (g_ScreenIndex < 0 || g_ScreenIndex >= (int)g_Layout.screens.size()) return;
    auto& elements = g_Layout.screens[g_ScreenIndex].elements;
    const float sx = bar.w / 2048.0f;
    const float sy = bar.h / 512.0f;
    const int baseZ = bar.z + 1;
    const float slotXs[10] = {172,347,522,697,873,1048,1223,1398,1574,1749};
    for (int i=0; i<10; ++i) {
        Element e; e.type="SkillSlot"; e.name="Skill Slot " + std::to_string(i == 9 ? 0 : i + 1); e.id="skill_slot_"+std::to_string(i+1)+"_"+std::to_string(GetTickCount()+i);
        e.text=""; e.x=bar.x+slotXs[i]*sx; e.y=bar.y+258*sy; e.w=155*sx; e.h=104*sy; e.z=baseZ+i; e.fontSize=18; e.padding=8;
        e.onClickAction="UseSkill"; e.parentId=bar.id; e.styleCss="skill-slot: "+std::to_string(i+1)+";";
        e.bg={0.03f,0.04f,0.03f,0.18f}; e.border={0.83f,0.67f,0.27f,0.42f}; e.textColor={0.86f,0.84f,0.70f,0.38f};
        elements.push_back(e);
    }
    for (int i=0; i<8; ++i) {
        Element e; e.type="SkillPageButton"; e.name="Skill Page " + std::to_string(i+1); e.id="skill_page_"+std::to_string(i+1)+"_"+std::to_string(GetTickCount()+20+i);
        e.text=""; e.x=bar.x+(126+i*42)*sx; e.y=bar.y+172*sy; e.w=36*sx; e.h=50*sy; e.z=baseZ+20+i; e.fontSize=14; e.padding=6;
        e.onClickAction="SetSkillPage"; e.parentId=bar.id; e.styleCss="skill-page: "+std::to_string(i+1)+";";
        e.bg={0.05f,0.07f,0.04f,0.32f}; e.border={0.83f,0.67f,0.27f,0.50f}; e.textColor={0.86f,0.92f,0.72f,0.86f};
        elements.push_back(e);
    }
    NormalizeZOrder(g_Layout.screens[g_ScreenIndex]);
}
static bool IsChildOfElement(const Element& e, const std::string& parentId) {
    return !parentId.empty() && e.parentId == parentId && e.id != parentId;
}
static bool IsSkillBarChild(const Element& e, const std::string& barId) {
    if (!IsChildOfElement(e, barId)) return false;
    return e.type == "SkillSlot" || e.type == "SkillPageButton" || e.type == "SkillPageChanger" || e.type == "SkillButton";
}
static void TranslateSkillBarChildren(Screen& screen, const std::string& barId, float dx, float dy) {
    if (dx == 0.0f && dy == 0.0f) return;
    for (auto& child : screen.elements) {
        if (!IsSkillBarChild(child, barId)) continue;
        child.x += dx;
        child.y += dy;
    }
}
static void TransformSkillBarChildren(Screen& screen, const std::string& barId, float oldX, float oldY, float oldW, float oldH, float newX, float newY, float newW, float newH) {
    if (oldW <= 0.0f || oldH <= 0.0f) {
        TranslateSkillBarChildren(screen, barId, newX - oldX, newY - oldY);
        return;
    }
    const float sx = newW / oldW;
    const float sy = newH / oldH;
    for (auto& child : screen.elements) {
        if (!IsSkillBarChild(child, barId)) continue;
        child.x = newX + (child.x - oldX) * sx;
        child.y = newY + (child.y - oldY) * sy;
        child.w *= sx;
        child.h *= sy;
    }
}
static bool HasVisitedParent(const std::vector<std::string>& visited, const std::string& parentId) {
    return std::find(visited.begin(), visited.end(), parentId) != visited.end();
}
static void TranslateElementChildrenRecursive(Screen& screen, const std::string& parentId, float dx, float dy, std::vector<std::string>& visited) {
    if (parentId.empty() || HasVisitedParent(visited, parentId)) return;
    visited.push_back(parentId);
    for (auto& child : screen.elements) {
        if (!IsChildOfElement(child, parentId)) continue;
        child.x += dx;
        child.y += dy;
        TranslateElementChildrenRecursive(screen, child.id, dx, dy, visited);
    }
}
static void TranslateElementChildren(Screen& screen, const std::string& parentId, float dx, float dy) {
    if (dx == 0.0f && dy == 0.0f) return;
    std::vector<std::string> visited;
    TranslateElementChildrenRecursive(screen, parentId, dx, dy, visited);
}
static void TransformElementChildrenRecursive(Screen& screen, const std::string& parentId, float oldX, float oldY, float oldW, float oldH, float newX, float newY, float newW, float newH, std::vector<std::string>& visited) {
    if (parentId.empty() || HasVisitedParent(visited, parentId)) return;
    visited.push_back(parentId);

    const float dx = newX - oldX;
    const float dy = newY - oldY;
    const bool canScale = oldW > 0.0f && oldH > 0.0f;
    const float sx = canScale ? (newW / oldW) : 1.0f;
    const float sy = canScale ? (newH / oldH) : 1.0f;
    const float visualScale = std::max(0.01f, std::min(sx, sy));

    for (auto& child : screen.elements) {
        if (!IsChildOfElement(child, parentId)) continue;

        const float childOldX = child.x;
        const float childOldY = child.y;
        const float childOldW = child.w;
        const float childOldH = child.h;

        if (canScale) {
            child.x = newX + (child.x - oldX) * sx;
            child.y = newY + (child.y - oldY) * sy;
            child.w = std::max(1.0f, child.w * sx);
            child.h = std::max(1.0f, child.h * sy);
            // Text fontSize stays independent of parent resize unless explicitly opted in.
            if (child.scaleWithParent) {
                child.fontSize = std::max(1.0f, child.fontSize * visualScale);
            }
            child.padding = std::max(0.0f, child.padding * visualScale);
            child.borderRadius = std::max(0.0f, child.borderRadius * visualScale);
        } else {
            child.x += dx;
            child.y += dy;
        }

        TransformElementChildrenRecursive(screen, child.id, childOldX, childOldY, childOldW, childOldH, child.x, child.y, child.w, child.h, visited);
    }
}
static void TransformElementChildren(Screen& screen, const std::string& parentId, float oldX, float oldY, float oldW, float oldH, float newX, float newY, float newW, float newH) {
    if (parentId.empty()) return;
    if (oldX == newX && oldY == newY && oldW == newW && oldH == newH) return;
    std::vector<std::string> visited;
    TransformElementChildrenRecursive(screen, parentId, oldX, oldY, oldW, oldH, newX, newY, newW, newH, visited);
}
static bool IsSkillBarChildType(const Element& e) {
    return e.type == "SkillSlot" || e.type == "SkillPageButton" || e.type == "SkillPageChanger" || e.type == "SkillButton";
}
static std::string SkillBarComboLabel(const Element& e) {
    std::string label = e.name.empty() ? e.id : e.name;
    if (label.empty()) label = e.type.empty() ? "Element" : e.type;
    return label + "  [" + e.id + "]";
}
static void DrawParentIdCombo(Screen& screen, Element& e) {
    const char* preview = e.parentId.empty() ? "(none)" : e.parentId.c_str();
    ImGui::PushID("ParentIdCombo");
    if (ImGui::BeginCombo("Parent Id", preview)) {
        const bool noneSelected = e.parentId.empty();
        if (ImGui::Selectable("(none)", noneSelected)) e.parentId.clear();
        for (auto& candidate : screen.elements) {
            if (candidate.id.empty() || candidate.id == e.id) continue;
            const bool selected = e.parentId == candidate.id;
            std::string label = SkillBarComboLabel(candidate);
            if (ImGui::Selectable(label.c_str(), selected)) e.parentId = candidate.id;
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::PopID();
}
static std::string ScreenComboLabel(const Screen& screen) {
    std::string label = screen.name.empty() ? screen.id : screen.name;
    if (label.empty()) label = "Screen";
    return label + "  [" + screen.id + "]";
}
static bool IsElementAction(const std::string& action) {
    return action == "ShowElement" || action == "HideElement" || action == "ToggleElement";
}
static void DrawActionCombo(const char* label, std::string& action, bool includeSkillActions = true) {
    const char* actions[] = { "None", "ShowScreen", "HideScreen", "ToggleScreen", "SwitchScreen", "CloseScreen", "ShowElement", "HideElement", "ToggleElement", "SetSkillPage", "UseSkill", "AllocateSkillPoint" };
    const char* preview = action.empty() ? "None" : action.c_str();
    ImGui::PushID(&action);
    if (ImGui::BeginCombo(label, preview)) {
        for (const char* candidate : actions) {
            if (!includeSkillActions && (strcmp(candidate, "SetSkillPage") == 0 || strcmp(candidate, "UseSkill") == 0 || strcmp(candidate, "AllocateSkillPoint") == 0))
                continue;
            const bool selected = (action.empty() && strcmp(candidate, "None") == 0) || action == candidate;
            if (ImGui::Selectable(candidate, selected))
                action = candidate;
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::PopID();
}
static std::string ElementComboLabel(const Screen& screen, const Element& element) {
    std::string label = element.name.empty() ? element.id : element.name;
    if (label.empty()) label = element.type.empty() ? "Element" : element.type;
    return label + "  [" + screen.id + "/" + element.id + "]";
}
static void DrawScreenCombo(const char* label, std::string& screenId) {
    const char* preview = screenId.empty() ? "(none)" : screenId.c_str();
    ImGui::PushID(&screenId);
    if (ImGui::BeginCombo(label, preview)) {
        if (ImGui::Selectable("(none)##screen_none", screenId.empty())) screenId.clear();
        for (auto& screen : g_Layout.screens) {
            const bool selected = screenId == screen.id;
            std::string item = ScreenComboLabel(screen);
            item += "##screen_" + screen.id;
            if (ImGui::Selectable(item.c_str(), selected))
                screenId = screen.id;
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::PopID();
}
static void DrawElementCombo(const char* label, std::string& elementId) {
    const char* preview = elementId.empty() ? "(none)" : elementId.c_str();
    ImGui::PushID(&elementId);
    if (ImGui::BeginCombo(label, preview)) {
        if (ImGui::Selectable("(none)##element_none", elementId.empty())) elementId.clear();
        for (auto& screen : g_Layout.screens) {
            for (auto& element : screen.elements) {
                if (element.id.empty()) continue;
                const bool selected = elementId == element.id;
                std::string item = ElementComboLabel(screen, element) + "##element_" + screen.id + "_" + element.id;
                if (ImGui::Selectable(item.c_str(), selected))
                    elementId = element.id;
                if (selected) ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::PopID();
}
static int FindHotkeyIndexForScreen(const std::string& screenId) {
    for (int i = 0; i < (int)g_Layout.hotkeys.size(); ++i)
        if (!IsElementAction(g_Layout.hotkeys[i].action) && g_Layout.hotkeys[i].targetScreen == screenId)
            return i;
    return -1;
}
static int FindHotkeyIndexForElement(const std::string& elementId) {
    for (int i = 0; i < (int)g_Layout.hotkeys.size(); ++i)
        if (IsElementAction(g_Layout.hotkeys[i].action) && g_Layout.hotkeys[i].targetElement == elementId)
            return i;
    return -1;
}
static void DrawHotkeyTarget(Hotkey& h) {
    if (IsElementAction(h.action)) {
        h.targetScreen.clear();
        DrawElementCombo("Target Element", h.targetElement);
    } else {
        h.targetElement.clear();
        DrawScreenCombo("Target Screen", h.targetScreen);
    }
}
static void DrawTargetLinkInput(Screen& screen, Element& e) {
    DrawParentIdCombo(screen, e);
    ImGui::SeparatorText("Click / Navigation");
    DrawActionCombo("OnClick Action", e.onClickAction);
    DrawScreenCombo("Target Screen", e.targetScreen);
    ImGui::TextDisabled("SwitchScreen hides the current screen, then opens Target Screen.");
}
static std::string ElementListLabel(const Element& e, int index) {
    std::string name = e.name.empty() ? e.id : e.name;
    if (name.empty()) name = e.type;
    return std::to_string(index) + "  " + name + "  [" + e.type + "]";
}
static void DuplicateSelectedElement() {
    if (g_ScreenIndex < 0 || g_ScreenIndex >= (int)g_Layout.screens.size()) return;
    auto& elements = g_Layout.screens[g_ScreenIndex].elements;
    if (g_ElementIndex < 0 || g_ElementIndex >= (int)elements.size()) return;
    Element copy = elements[g_ElementIndex];
    copy.id += "_copy";
    copy.name += " Copy";
    copy.x += 24.0f;
    copy.y += 24.0f;
    copy.z = (int)elements.size();
    elements.push_back(copy);
    g_ElementIndex = (int)elements.size() - 1;
}
static void DeleteSelectedElement() {
    if (g_ScreenIndex < 0 || g_ScreenIndex >= (int)g_Layout.screens.size()) return;
    auto& elements = g_Layout.screens[g_ScreenIndex].elements;
    if (g_ElementIndex < 0 || g_ElementIndex >= (int)elements.size()) return;
    elements.erase(elements.begin() + g_ElementIndex);
    if (g_ElementIndex >= (int)elements.size()) g_ElementIndex = (int)elements.size() - 1;
}
static void NormalizeZOrder(Screen& screen) {
    std::sort(screen.elements.begin(), screen.elements.end(), [](const Element& a, const Element& b) {
        if (a.z == b.z) return a.id < b.id;
        return a.z < b.z;
    });
    for (int i = 0; i < (int)screen.elements.size(); ++i) screen.elements[i].z = i;
}
static void SelectElementById(const std::string& id) {
    if (g_ScreenIndex < 0 || g_ScreenIndex >= (int)g_Layout.screens.size()) return;
    auto& elements = g_Layout.screens[g_ScreenIndex].elements;
    for (int i = 0; i < (int)elements.size(); ++i) {
        if (elements[i].id == id) { g_ElementIndex = i; return; }
    }
    g_ElementIndex = -1;
}
static void MoveSelectedZ(int delta) {
    if (g_ScreenIndex < 0 || g_ScreenIndex >= (int)g_Layout.screens.size()) return;
    auto& screen = g_Layout.screens[g_ScreenIndex];
    if (g_ElementIndex < 0 || g_ElementIndex >= (int)screen.elements.size()) return;
    std::string selectedId = screen.elements[g_ElementIndex].id;
    screen.elements[g_ElementIndex].z += delta;
    NormalizeZOrder(screen);
    SelectElementById(selectedId);
}
static void SetSelectedZ(int z) {
    if (g_ScreenIndex < 0 || g_ScreenIndex >= (int)g_Layout.screens.size()) return;
    auto& screen = g_Layout.screens[g_ScreenIndex];
    if (g_ElementIndex < 0 || g_ElementIndex >= (int)screen.elements.size()) return;
    std::string selectedId = screen.elements[g_ElementIndex].id;
    screen.elements[g_ElementIndex].z = z;
    NormalizeZOrder(screen);
    SelectElementById(selectedId);
}
static Element* FindElementById(const std::string& id) {
    if (g_ScreenIndex < 0 || g_ScreenIndex >= (int)g_Layout.screens.size()) return nullptr;
    for (auto& element : g_Layout.screens[g_ScreenIndex].elements) {
        if (element.id == id) return &element;
    }
    return nullptr;
}
static void OpenCssEditor(const Element& element, bool textMode = false) {
    strncpy_s(g_CssEditorBuffer, textMode ? element.textStyleCss.c_str() : element.styleCss.c_str(), _TRUNCATE);
    g_CssEditorElementId = element.id;
    g_CssEditorTextMode = textMode;
    g_OpenCssEditorRequested = true;
}
static void DrawCssEditorModal() {
    if (g_OpenCssEditorRequested) {
        ImGui::OpenPopup("CSS Editor");
        g_OpenCssEditorRequested = false;
    }
    ImGui::SetNextWindowSize(ImVec2(900, 560), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("CSS Editor", nullptr, ImGuiWindowFlags_NoSavedSettings)) return;

    Element* element = FindElementById(g_CssEditorElementId);
    if (!element) {
        ImGui::TextDisabled("Selected element is not available.");
        if (ImGui::Button("Close")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    ImGui::Text("Element: %s", element->id.c_str());
    ImGui::TextDisabled(g_CssEditorTextMode ? "Text CSS: font-size, color, padding, text-left, text-top." : "Element CSS: position, size, background, border, texture.");
    bool cssChanged = false;
    ImGui::BeginChild("css_text", ImVec2(570, 420), true);
    cssChanged |= ImGui::InputTextMultiline("##css_editor", g_CssEditorBuffer, sizeof(g_CssEditorBuffer), ImVec2(-1, -1), ImGuiInputTextFlags_AllowTabInput);
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("css_suggestions", ImVec2(0, 420), true);
    ImGui::Text("Suggestions");
    ImGui::InputText("Filter", g_CssPropertyFilter, sizeof(g_CssPropertyFilter));
    const struct { const char* label; const char* snippet; } elementSnippets[] = {
        {"Position", "left: 40px;\ntop: 40px;"},
        {"Size", "width: 320px;\nheight: 64px;"},
        {"Layer", "z-index: 10;"},
        {"Background", "background-color: #202632;"},
        {"Text Color", "color: #FFFFFF;"},
        {"Border Color", "border-color: #111827;"},
        {"Radius", "border-radius: 12px;"},
        {"Opacity", "opacity: 0.92;"},
        {"Image Opacity", "image-opacity: 1;"},
        {"Padding", "padding: 8px;"},
        {"Font Size", "font-size: 16px;"},
        {"Texture", "texture: UI/Panels/info_panel.png;"},
        {"Image Mode", "image-mode: Stretch;"},
        {"Skill Bar", "texture: UI/Panels/skill_bar.png;\nskill-pages: 8;\npage-indicator-left: 126px;\npage-indicator-top: 172px;\npage-indicator-width: 350px;\npage-indicator-height: 82px;"},
        {"Hide", "display: none;"}
    };
    const struct { const char* label; const char* snippet; } textSnippets[] = {
        {"Font Size", "font-size: 18px;"},
        {"Text Color", "color: #FFFFFF;"},
        {"Text Position", "text-left: 8px;\ntext-top: 6px;"},
        {"Text Padding", "padding: 8px;"},
        {"Faded Text", "color: #FFFFFF66;\nfont-size: 14px;"}
    };
    std::string filter = Lower(g_CssPropertyFilter);
    if (g_CssEditorTextMode) {
        for (auto& item : textSnippets) {
            std::string label = Lower(item.label);
            std::string snippet = Lower(item.snippet);
            if (!filter.empty() && label.find(filter) == std::string::npos && snippet.find(filter) == std::string::npos) continue;
            if (ImGui::Button(item.label, ImVec2(-1, 0))) { AppendCssSnippet(item.snippet); cssChanged = true; }
        }
    } else {
        for (auto& item : elementSnippets) {
            std::string label = Lower(item.label);
            std::string snippet = Lower(item.snippet);
            if (!filter.empty() && label.find(filter) == std::string::npos && snippet.find(filter) == std::string::npos) continue;
            if (ImGui::Button(item.label, ImVec2(-1, 0))) { AppendCssSnippet(item.snippet); cssChanged = true; }
        }
    }
    ImGui::Separator();
    if (ImGui::Button("Fill From Element", ImVec2(-1, 0))) {
        strncpy_s(g_CssEditorBuffer, g_CssEditorTextMode ? TextCssFromElement(*element).c_str() : CssFromElement(*element).c_str(), _TRUNCATE);
        cssChanged = true;
    }
    ImGui::EndChild();

    if (cssChanged) {
        if (g_CssEditorTextMode) {
            element->textStyleCss = g_CssEditorBuffer;
            ApplyTextCssToElement(*element, element->textStyleCss);
        } else {
            element->styleCss = g_CssEditorBuffer;
            ApplyCssToElement(*element, element->styleCss);
        }
        if (g_ScreenIndex >= 0 && g_ScreenIndex < (int)g_Layout.screens.size()) NormalizeZOrder(g_Layout.screens[g_ScreenIndex]);
        SelectElementById(g_CssEditorElementId);
        element = FindElementById(g_CssEditorElementId);
    }

    if (ImGui::Button("Apply & Close", ImVec2(120, 0))) {
        if (g_CssEditorTextMode) {
            element->textStyleCss = g_CssEditorBuffer;
            ApplyTextCssToElement(*element, element->textStyleCss);
        } else {
            element->styleCss = g_CssEditorBuffer;
            ApplyCssToElement(*element, element->styleCss);
        }
        if (g_ScreenIndex >= 0 && g_ScreenIndex < (int)g_Layout.screens.size()) NormalizeZOrder(g_Layout.screens[g_ScreenIndex]);
        SelectElementById(g_CssEditorElementId);
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    ImGui::TextDisabled(g_CssEditorTextMode ? "Supports: font-size/color/padding/text-left/text-top" : "Supports: left/top/width/height/z-index/colors/radius/opacity/padding/font-size/texture");
    ImGui::EndPopup();
}
static void DrawCanvas() {
    ImGui::Checkbox("Game Preview", &g_GamePreview);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120);
    ImGui::SliderInt("Skill Page", &g_GamePreviewSkillPage, 1, 8);
    ImGui::SameLine();
    if (!g_GamePreview) {
        ImGui::Text("Zoom: %.0f%%", g_CanvasZoom * 100.0f);
        ImGui::SameLine();
        if (ImGui::Button("Reset View")) { g_CanvasZoom = 0.65f; g_CanvasPan = ImVec2(20.0f, 20.0f); }
        ImGui::SameLine();
        ImGui::TextDisabled("Mouse wheel: zoom | Middle drag / Arrow keys: pan");
    } else {
        ImGui::TextDisabled("Read-only game viewport preview");
    }
    ImGui::BeginChild("canvas", ImVec2(0,0), true, ImGuiWindowFlags_HorizontalScrollbar);
    ImGuiIO& io = ImGui::GetIO();
    const bool hovered = ImGui::IsWindowHovered();
    const bool canvasInteractive = !g_GamePreview && hovered && !ImGui::IsAnyItemActive();
    if (canvasInteractive && io.MouseWheel != 0.0f) {
        const ImVec2 mouse = io.MousePos;
        const ImVec2 before((mouse.x - ImGui::GetCursorScreenPos().x - g_CanvasPan.x) / g_CanvasZoom,
                            (mouse.y - ImGui::GetCursorScreenPos().y - g_CanvasPan.y) / g_CanvasZoom);
        g_CanvasZoom = std::clamp(g_CanvasZoom + io.MouseWheel * 0.08f, 0.15f, 4.0f);
        g_CanvasPan.x = mouse.x - ImGui::GetCursorScreenPos().x - before.x * g_CanvasZoom;
        g_CanvasPan.y = mouse.y - ImGui::GetCursorScreenPos().y - before.y * g_CanvasZoom;
    }
    if (canvasInteractive && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
        g_CanvasPan.x += io.MouseDelta.x;
        g_CanvasPan.y += io.MouseDelta.y;
    }
    if (canvasInteractive) {
        const float step = io.KeyShift ? 40.0f : 12.0f;
        if (ImGui::IsKeyDown(ImGuiKey_LeftArrow))  g_CanvasPan.x += step;
        if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) g_CanvasPan.x -= step;
        if (ImGui::IsKeyDown(ImGuiKey_UpArrow))    g_CanvasPan.y += step;
        if (ImGui::IsKeyDown(ImGuiKey_DownArrow))  g_CanvasPan.y -= step;
    }
    ImDrawList* dl=ImGui::GetWindowDrawList();
    ImVec2 childPos = ImGui::GetCursorScreenPos();
    ImVec2 childAvail = ImGui::GetContentRegionAvail();
    float scale = g_CanvasZoom;
    ImVec2 origin = Add(childPos, g_CanvasPan);
    if (g_GamePreview) {
        scale = std::max(0.05f, std::min(childAvail.x / g_Layout.canvasW, childAvail.y / g_Layout.canvasH));
        ImVec2 previewSize(g_Layout.canvasW * scale, g_Layout.canvasH * scale);
        origin = Add(childPos, ImVec2(std::max(0.0f, (childAvail.x - previewSize.x) * 0.5f), std::max(0.0f, (childAvail.y - previewSize.y) * 0.5f)));
        dl->AddRectFilled(childPos, Add(childPos, childAvail), IM_COL32(12, 14, 18, 255));
    }
    ImVec2 size(g_Layout.canvasW*scale,g_Layout.canvasH*scale);
    dl->AddRectFilled(origin, Add(origin,size), g_GamePreview ? IM_COL32(28, 31, 36, 255) : ToU32(g_Layout.canvasBg));
    dl->AddRect(origin, Add(origin,size), g_GamePreview ? IM_COL32(32,32,32,255) : IM_COL32(120,120,120,255));
    if (g_ScreenIndex>=0 && g_ScreenIndex<(int)g_Layout.screens.size()) {
        auto& els=g_Layout.screens[g_ScreenIndex].elements;
        std::vector<int> order(els.size());
        for (int i=0;i<(int)order.size();++i) order[i]=i;
        std::sort(order.begin(), order.end(), [&](int a, int b){ return els[a].z < els[b].z; });
        for (int drawIndex : order){ auto& e=els[drawIndex]; if(!e.visible) continue; ImVec2 p=Add(origin, ImVec2(e.x*scale,e.y*scale)); ImVec2 q=Add(p, ImVec2(e.w*scale,e.h*scale)); float r=e.borderRadius*scale;
            ComPtr<ID3D11ShaderResourceView> srv; if(e.type!="SkillBar"&&e.type!="Minimap"&&!e.texture.empty() && LoadTexture(e.texture,&srv)) dl->AddImageRounded((ImTextureID)srv.Get(),p,q,ImVec2(0,0),ImVec2(1,1),IM_COL32(255,255,255,(int)(255*e.imageOpacity*e.opacity)),r);
            else if(e.type!="SkillBar"&&e.type!="Minimap") dl->AddRectFilled(p,q,ToU32(e.bg,e.opacity),r);
            if(e.type=="Minimap"){
                const ImVec2 innerMin(p.x+4*scale,p.y+4*scale);
                const ImVec2 innerMax(q.x-4*scale,q.y-4*scale);
                const ImVec2 c((innerMin.x+innerMax.x)*0.5f,(innerMin.y+innerMax.y)*0.5f);
                dl->AddRectFilled(ImVec2(p.x+2,p.y+3),ImVec2(q.x+2,q.y+3),IM_COL32(0,0,0,(int)(82*e.opacity)),0.0f);
                dl->AddRectFilled(p,q,ToU32(e.bg,e.opacity),0.0f);
                bool hasMap=!e.texture.empty()&&LoadTexture(e.texture,&srv);
                if(hasMap) dl->AddImage((ImTextureID)srv.Get(),innerMin,innerMax,ImVec2(0.38f,0.38f),ImVec2(0.62f,0.62f),IM_COL32(255,255,255,(int)(205*e.imageOpacity*e.opacity)));
                else dl->AddRectFilled(innerMin,innerMax,IM_COL32(16,36,30,(int)(225*e.opacity)),0.0f);
                for(int i=1;i<5;++i){
                    float gx=innerMin.x+(innerMax.x-innerMin.x)*(float)i/5.0f;
                    float gy=innerMin.y+(innerMax.y-innerMin.y)*(float)i/5.0f;
                    dl->AddLine(ImVec2(gx,innerMin.y),ImVec2(gx,innerMax.y),IM_COL32(44,130,92,(int)(72*e.opacity)),1.0f);
                    dl->AddLine(ImVec2(innerMin.x,gy),ImVec2(innerMax.x,gy),IM_COL32(44,130,92,(int)(72*e.opacity)),1.0f);
                }
                dl->AddRect(p,q,IM_COL32(194,153,61,(int)(242*e.opacity)),0.0f,0,2.5f);
                dl->AddRect(innerMin,innerMax,IM_COL32(36,204,138,(int)(82*e.opacity)),0.0f,0,1.0f);
                dl->AddText(ImVec2(c.x-5,innerMin.y+14),IM_COL32(219,245,184,(int)(224*e.opacity)),"N");
                const float m=std::max(4.0f,std::min(e.w*scale,e.h*scale)*0.035f);
                dl->AddCircleFilled(c,m,IM_COL32(38,191,255,(int)(245*e.opacity)),24);
            }            if(e.type=="HealthBar"||e.type=="ManaBar"||e.type=="ProgressBar"){ float previewPct=e.type=="ManaBar"?0.42f:0.65f; if(e.type=="ProgressBar") previewPct=0.75f; dl->AddRectFilled(Add(p, ImVec2(3,3)), ImVec2(p.x+(e.w*scale-6)*previewPct,p.y+e.h*scale-3), ToU32(e.fg,e.opacity), std::max(0.f,r-3)); }
            if(e.type=="SkillBar"){
                bool hasTexture=!e.texture.empty()&&LoadTexture(e.texture,&srv);
                if(hasTexture) dl->AddImageRounded((ImTextureID)srv.Get(),p,q,ImVec2(0,0),ImVec2(1,1),IM_COL32(255,255,255,(int)(255*e.imageOpacity*e.opacity)),r);
                else dl->AddRectFilled(p,q,ToU32(e.bg,e.opacity),r);
                const float assetW=2048.0f, assetH=512.0f;
                float ix=p.x+(ReadCssInt(e.styleCss,"page-indicator-left",126)/assetW)*e.w*scale;
                float iy=p.y+(ReadCssInt(e.styleCss,"page-indicator-top",172)/assetH)*e.h*scale;
                float iw=(ReadCssInt(e.styleCss,"page-indicator-width",350)/assetW)*e.w*scale;
                float ih=(ReadCssInt(e.styleCss,"page-indicator-height",82)/assetH)*e.h*scale;
                float fs=std::max(10.0f,(float)ReadCssInt(e.textStyleCss,"font-size",(int)e.fontSize)*scale);
                dl->AddText(ImGui::GetFont(), fs, ImVec2(ix+iw*0.5f-fs*0.25f,iy+ih*0.5f-fs*0.55f),ToU32(e.textColor,e.opacity),"1");
                if(!e.text.empty()){
                    float tx=p.x+(ReadCssInt(e.styleCss,"dynamic-text-left",816)/assetW)*e.w*scale;
                    float ty=p.y+(ReadCssInt(e.styleCss,"dynamic-text-top",181)/assetH)*e.h*scale;
                    dl->AddText(ImGui::GetFont(), fs, ImVec2(tx,ty),ToU32(e.textColor,e.opacity),e.text.c_str());
                }
            }
            if(e.type!="Minimap") dl->AddRect(p,q,ToU32(e.border,e.opacity),r,0,1.f);
            if (!g_GamePreview && drawIndex == g_ElementIndex) {
                dl->AddRect(Add(p, ImVec2(-2, -2)), Add(q, ImVec2(2, 2)), IM_COL32(30, 255, 120, 255), r + 2.0f, 0, 3.0f);
            }
            std::string displayText=e.text;
            if(e.id=="Skill_Page_Number_Label"||e.name=="Skill Page Number") displayText=std::to_string(g_GamePreviewSkillPage);
            if(e.id=="Coordinate_X"||e.name=="Coordinate_X") displayText="128.4";
            if(e.id=="Coordinate_Y"||e.name=="Coordinate_Y") displayText="-36.7";
            if(e.id=="Label_MapName"||e.name=="Label_MapName") displayText="HomeTown";
            if(e.id=="Label_User_Nickname"||e.name=="Label_User_Nickname") displayText="Admin";
            if(e.id=="Label_Server_Name"||e.name=="Label_Server_Name") displayText="Homec Online / Channel 1";
            if(e.type=="HealthBar") displayText="HP 65 / 100";
            if(e.type=="ManaBar") displayText="MP 42 / 100";
            if(e.type=="InputBox"&&displayText.empty()) displayText="Type message...";
            if(displayText.empty()&&e.type=="SkillSlot"){ int slot=std::clamp(ReadCssInt(e.styleCss,"skill-slot",1),1,10); displayText=slot==10?"0":std::to_string(slot); }
            if(displayText.empty()&&(e.type=="SkillPageButton"||e.type=="SkillPageChanger")){ int page=std::clamp(ReadCssInt(e.styleCss,"skill-page",1),1,8); displayText=std::to_string(page); }
            if(!displayText.empty()){
                std::string leftValue=ReadCssValue(e.textStyleCss,CssHasProperty(e.textStyleCss,"text-left")?"text-left":"left");
                std::string topValue=ReadCssValue(e.textStyleCss,CssHasProperty(e.textStyleCss,"text-top")?"text-top":"top");
                // Pull text-layout overrides from textStyleCss when not set on the element directly.
                std::string alignCss=Lower(ReadCssValue(e.textStyleCss,CssHasProperty(e.textStyleCss,"text-align")?"text-align":"align"));
                std::string vAlignCss=Lower(ReadCssValue(e.textStyleCss,CssHasProperty(e.textStyleCss,"vertical-align")?"vertical-align":"valign"));
                std::string hAlign=!e.textAlign.empty()?Lower(e.textAlign):alignCss;
                std::string vAlign=!e.textVerticalAlign.empty()?Lower(e.textVerticalAlign):vAlignCss;
                bool clipText=CssHasProperty(e.textStyleCss,"clip")?(Lower(ReadCssValue(e.textStyleCss,"clip"))!="false"):e.clip;
                bool autoFit=CssHasProperty(e.textStyleCss,"auto-fit")?(Lower(ReadCssValue(e.textStyleCss,"auto-fit"))=="true"):e.autoFit;
                float minFs=ReadCssFloatValue(e.textStyleCss,"min-font-size",e.minFontSize>0?e.minFontSize:12.0f);
                float padL=CssHasProperty(e.textStyleCss,"padding-left")?ReadCssFloatValue(e.textStyleCss,"padding-left",e.paddingLeft):e.paddingLeft;
                float padR=CssHasProperty(e.textStyleCss,"padding-right")?ReadCssFloatValue(e.textStyleCss,"padding-right",e.paddingRight):e.paddingRight;
                float padT=CssHasProperty(e.textStyleCss,"padding-top")?ReadCssFloatValue(e.textStyleCss,"padding-top",e.paddingTop):e.paddingTop;
                float padB=CssHasProperty(e.textStyleCss,"padding-bottom")?ReadCssFloatValue(e.textStyleCss,"padding-bottom",e.paddingBottom):e.paddingBottom;

                // Base font size: the element's own fontSize. The canvas-zoom 'scale' is the only
                // multiplier (so the on-canvas text matches what the runtime renderer will draw at
                // that zoom level). Parent resize NEVER multiplies this value.
                float baseFs=std::max(6.0f,ReadCssFloatValue(e.textStyleCss,"font-size",e.fontSize));
                float fs=std::max(6.0f,baseFs*scale);

                bool useExplicitAlign=!hAlign.empty()||!vAlign.empty();
                if(!useExplicitAlign && !leftValue.empty() && !topValue.empty()){
                    // Legacy CSS-positioned text path (kept for back-compat).
                    float tx=CssValueIsPercent(leftValue)?e.w*scale*(std::strtof(leftValue.c_str(),nullptr)/100.0f):std::strtof(leftValue.c_str(),nullptr)*scale;
                    float ty=CssValueIsPercent(topValue)?e.h*scale*(std::strtof(topValue.c_str(),nullptr)/100.0f):std::strtof(topValue.c_str(),nullptr)*scale;
                    std::string transform=Lower(ReadCssValue(e.textStyleCss,"transform"));
                    if(transform.find("translate")!=std::string::npos&&transform.find("-50%")!=std::string::npos){ ImVec2 textSize=ImGui::CalcTextSize(displayText.c_str()); tx-=textSize.x*0.5f*(fs/ImGui::GetFontSize()); ty-=fs*0.55f; }
                    ImVec2 textPos(std::floor(p.x+tx),std::floor(p.y+ty));
                    if(clipText) dl->PushClipRect(p,q,true);
                    if(CssHasProperty(e.textStyleCss,"text-shadow")){ dl->AddText(ImGui::GetFont(),fs,Add(textPos,ImVec2(1,1)),IM_COL32(0,0,0,(int)(220*e.opacity)),displayText.c_str()); dl->AddText(ImGui::GetFont(),fs,Add(textPos,ImVec2(0,2)),IM_COL32(0,0,0,(int)(170*e.opacity)),displayText.c_str()); }
                    dl->AddText(ImGui::GetFont(),fs,textPos,ToU32(e.textColor,e.opacity),displayText.c_str());
                    if(clipText) dl->PopClipRect();
                    if(e.type=="InputBox"){
                        ImVec2 textSize=ImGui::CalcTextSize(displayText.c_str());
                        float caretX=std::min(q.x-6.0f*scale,textPos.x+textSize.x+3.0f*scale);
                        dl->AddLine(ImVec2(caretX,p.y+5.0f*scale),ImVec2(caretX,q.y-5.0f*scale),IM_COL32(230,220,170,(int)(190*e.opacity)),1.0f);
                    }
                } else {
                    // Layout-based text path: compute text rect from parent + paddings, then align.
                    const float textRectX=p.x + padL*scale;
                    const float textRectY=p.y + padT*scale;
                    const float textRectW=std::max(0.0f, e.w*scale - (padL+padR)*scale);
                    const float textRectH=std::max(0.0f, e.h*scale - (padT+padB)*scale);

                    // autoFit: shrink fontSize until the text fits horizontally, but never below minFs.
                    if(autoFit && textRectW>0.0f){
                        ImFont* font=ImGui::GetFont();
                        float refFs=ImGui::GetFontSize();
                        float trial=fs;
                        const float floorPx=std::max(6.0f,minFs*scale);
                        ImVec2 ts=font->CalcTextSizeA(trial,FLT_MAX,0.0f,displayText.c_str());
                        // CalcTextSizeA already returns size at 'trial', so use it directly.
                        while(ts.x>textRectW && trial>floorPx){
                            trial=std::max(floorPx,trial-1.0f);
                            ts=font->CalcTextSizeA(trial,FLT_MAX,0.0f,displayText.c_str());
                            if(trial<=floorPx) break;
                        }
                        fs=trial;
                        (void)refFs;
                    }
                    ImVec2 textSize=ImGui::GetFont()->CalcTextSizeA(fs,FLT_MAX,0.0f,displayText.c_str());
                    float tx=textRectX;
                    if(hAlign=="center") tx=textRectX+(textRectW-textSize.x)*0.5f;
                    else if(hAlign=="right") tx=textRectX+(textRectW-textSize.x);
                    float ty=textRectY;
                    if(vAlign=="middle"||vAlign=="center") ty=textRectY+(textRectH-textSize.y)*0.5f;
                    else if(vAlign=="bottom") ty=textRectY+(textRectH-textSize.y);
                    // Pixel-perfect snap so glyphs are not blurred by sub-pixel positioning.
                    ImVec2 textPos(std::floor(tx),std::floor(ty));
                    if(clipText) dl->PushClipRect(p,q,true);
                    if(CssHasProperty(e.textStyleCss,"text-shadow")){ dl->AddText(ImGui::GetFont(),fs,Add(textPos,ImVec2(1,1)),IM_COL32(0,0,0,(int)(220*e.opacity)),displayText.c_str()); dl->AddText(ImGui::GetFont(),fs,Add(textPos,ImVec2(0,2)),IM_COL32(0,0,0,(int)(170*e.opacity)),displayText.c_str()); }
                    dl->AddText(ImGui::GetFont(),fs,textPos,ToU32(e.textColor,e.opacity),displayText.c_str());
                    if(clipText) dl->PopClipRect();
                    if(e.type=="InputBox"){
                        float caretX=std::min(q.x-6.0f*scale,textPos.x+textSize.x+3.0f*scale);
                        dl->AddLine(ImVec2(caretX,p.y+5.0f*scale),ImVec2(caretX,q.y-5.0f*scale),IM_COL32(230,220,170,(int)(190*e.opacity)),1.0f);
                    }
                }
            }
            const bool elementHovered = canvasInteractive && ImGui::IsMouseHoveringRect(p,q);
            if(canvasInteractive&&ImGui::IsMouseClicked(0)&&elementHovered) g_ElementIndex=drawIndex;
            if(canvasInteractive&&drawIndex==g_ElementIndex&&elementHovered&&ImGui::IsMouseDragging(ImGuiMouseButton_Left,0.0f)){
                const float dx=io.MouseDelta.x/scale;
                const float dy=io.MouseDelta.y/scale;
                e.x+=dx;
                e.y+=dy;
                TranslateElementChildren(g_Layout.screens[g_ScreenIndex], e.id, dx, dy);
            }
        }
    }
    ImGui::Dummy(g_GamePreview ? childAvail : Add(size, ImVec2(20,20))); ImGui::EndChild();
}
static void DrawUI() {
    if(ImGui::BeginMainMenuBar()){ if(ImGui::MenuItem("New")) NewLayout(); if(ImGui::MenuItem("Open")){auto p=OpenLayoutDialog(); if(!p.empty()) LoadLayout(p);} if(ImGui::MenuItem("Save")) SaveLayout(g_LayoutPath); if(ImGui::MenuItem("Save As")){auto p=SaveLayoutDialog(); if(!p.empty()) SaveLayout(p);} if(ImGui::MenuItem("Exit")) PostMessage(g_hWnd, WM_CLOSE, 0, 0); ImGui::EndMainMenuBar(); }
    ImGui::SetNextWindowPos(ImVec2(0,24),ImGuiCond_Always); ImGui::SetNextWindowSize(ImVec2(260,ImGui::GetIO().DisplaySize.y-24),ImGuiCond_Always);
    ImGui::Begin("Tools",nullptr,ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoCollapse);
    if(ImGui::Button("Add Screen")) g_Layout.screens.push_back({"screen_"+std::to_string(g_Layout.screens.size()+1),"New Screen"});
    for(int i=0;i<(int)g_Layout.screens.size();++i){ if(ImGui::Selectable(g_Layout.screens[i].name.c_str(),i==g_ScreenIndex)){g_ScreenIndex=i;g_ElementIndex=-1;} }
    ImGui::Separator(); const char* types[]={"HealthBar","ManaBar","ProgressBar","SkillBar","SkillSlot","SkillPageChanger","SkillPageButton","SkillButton","OptionsPanel","Button","Label","InputBox","Panel","Nameplate","Minimap"}; for(auto t:types) if(ImGui::Button(t,ImVec2(220,0))) AddElement(t);
    if(ImGui::Button("EXP Box",ImVec2(220,0))) AddExpBoxPreset();
    ImGui::Separator();
    ImGui::Text("Elements in selected screen");
    if (g_ScreenIndex>=0 && g_ScreenIndex<(int)g_Layout.screens.size()) {
        auto& elements = g_Layout.screens[g_ScreenIndex].elements;
        std::vector<int> order(elements.size());
        for (int i=0; i<(int)order.size(); ++i) order[i]=i;
        std::sort(order.begin(), order.end(), [&](int a, int b){ return elements[a].z < elements[b].z; });
        ImGui::BeginChild("element_list", ImVec2(0, 210), true);
        if (elements.empty()) {
            ImGui::TextDisabled("No elements on this screen.");
        }
        for (int i : order) {
            auto label = ElementListLabel(elements[i], i);
            if (ImGui::Selectable(label.c_str(), i == g_ElementIndex)) {
                g_ElementIndex = i;
                g_HotkeyIndex = -1;
            }
            if (ImGui::BeginPopupContextItem()) {
                if (ImGui::MenuItem("Duplicate")) { g_ElementIndex = i; DuplicateSelectedElement(); }
                if (ImGui::MenuItem("Delete")) { g_ElementIndex = i; DeleteSelectedElement(); ImGui::EndPopup(); break; }
                ImGui::EndPopup();
            }
        }
        ImGui::EndChild();
        if (ImGui::Button("Duplicate Selected", ImVec2(220, 0))) DuplicateSelectedElement();
        if (ImGui::Button("Delete Selected", ImVec2(220, 0))) DeleteSelectedElement();
    }
    ImGui::Separator(); ImGui::Text("Hotkeys"); for(int i=0;i<(int)g_Layout.hotkeys.size();++i){ auto& hk=g_Layout.hotkeys[i]; auto target=IsElementAction(hk.action)?hk.targetElement:hk.targetScreen; auto label=hk.key+" -> "+hk.action+" -> "+target+"##hotkey_"+std::to_string(i); if(ImGui::Selectable(label.c_str(),i==g_HotkeyIndex)){g_HotkeyIndex=i;g_ElementIndex=-1;} } if(ImGui::Button("Add Hotkey")) g_Layout.hotkeys.push_back({"F1","ToggleScreen", g_ScreenIndex>=0?g_Layout.screens[g_ScreenIndex].id:""});
    ImGui::End();
    ImGui::SetNextWindowPos(ImVec2(260,24),ImGuiCond_Always); ImGui::SetNextWindowSize(ImVec2(ImGui::GetIO().DisplaySize.x-620,ImGui::GetIO().DisplaySize.y-24),ImGuiCond_Always); ImGui::Begin("Canvas",nullptr,ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoCollapse); DrawCanvas(); ImGui::End();
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x-360,24),ImGuiCond_Always); ImGui::SetNextWindowSize(ImVec2(360,ImGui::GetIO().DisplaySize.y-24),ImGuiCond_Always); ImGui::Begin("Properties",nullptr,ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoCollapse);
    if(g_ScreenIndex>=0&&g_ScreenIndex<(int)g_Layout.screens.size()){ auto& s=g_Layout.screens[g_ScreenIndex]; if(ImGui::CollapsingHeader("Screen",ImGuiTreeNodeFlags_DefaultOpen)){InputTextStr("Id",s.id);InputTextStr("Name",s.name);ImGui::Checkbox("Starts Visible",&s.startsVisible);ImGui::Checkbox("Modal",&s.modal);ImGui::Checkbox("Pauses Game Input",&s.pausesGameInput);ImGui::SeparatorText("Open Key");int hk=FindHotkeyIndexForScreen(s.id);if(hk<0){ImGui::TextDisabled("No key assigned.");if(ImGui::Button("Add Key For This Screen")){g_Layout.hotkeys.push_back({"Escape","ToggleScreen",s.id});g_HotkeyIndex=(int)g_Layout.hotkeys.size()-1;}}else{auto& h=g_Layout.hotkeys[hk];InputTextStr("Key",h.key);DrawActionCombo("Key Action",h.action,false);DrawHotkeyTarget(h);if(ImGui::Button("Remove Key")){g_Layout.hotkeys.erase(g_Layout.hotkeys.begin()+hk);if(g_HotkeyIndex==hk)g_HotkeyIndex=-1;}}} }
    if(g_ScreenIndex>=0&&g_ScreenIndex<(int)g_Layout.screens.size()&&g_ElementIndex>=0&&g_ElementIndex<(int)g_Layout.screens[g_ScreenIndex].elements.size()){
        auto& screen=g_Layout.screens[g_ScreenIndex];
        auto& e=screen.elements[g_ElementIndex];
        if(ImGui::CollapsingHeader("Element",ImGuiTreeNodeFlags_DefaultOpen)){
            InputTextStr("Id",e.id);InputTextStr("Name",e.name);InputTextStr("Type",e.type);InputTextStr("Text",e.text);
            const float oldX=e.x,oldY=e.y,oldW=e.w,oldH=e.h;
            if(ImGui::DragFloat2("Position",&e.x,1))
                TranslateElementChildren(screen,e.id,e.x-oldX,e.y-oldY);
            if(ImGui::DragFloat2("Size",&e.w,1,1,4000))
                TransformElementChildren(screen,e.id,oldX,oldY,oldW,oldH,e.x,e.y,e.w,e.h);
            int z=e.z;if(ImGui::DragInt("Z Index",&z,1,0,999)) SetSelectedZ(z);if(ImGui::Button("Send Back")) SetSelectedZ(0);ImGui::SameLine();if(ImGui::Button("Down")) MoveSelectedZ(-1);ImGui::SameLine();if(ImGui::Button("Up")) MoveSelectedZ(1);ImGui::SameLine();if(ImGui::Button("Bring Front")) SetSelectedZ(999);ImGui::DragFloat("Font Size",&e.fontSize,1,6,96);ImGui::Checkbox("Visible",&e.visible);ImGui::Checkbox("Draggable In Game",&e.draggableInGame);InputTextStr("Anchor",e.anchor);InputTextStr("Texture",e.texture);ImGui::SameLine(); if(ImGui::Button("...")){auto p=OpenImageDialog(); if(!p.empty()) e.texture=p;} ImGui::ColorEdit4("Background",&e.bg.r);ImGui::ColorEdit4("Foreground",&e.fg.r);ImGui::ColorEdit4("Border",&e.border.r);ImGui::ColorEdit4("Text Color",&e.textColor.r);ImGui::DragFloat("Border Radius",&e.borderRadius,1,0,200);ImGui::SliderFloat("Opacity",&e.opacity,0,1);ImGui::SliderFloat("Image Opacity",&e.imageOpacity,0,1);InputTextStr("Image Mode",e.imageMode);ImGui::DragFloat("Padding",&e.padding,1,0,100);if(ImGui::Button("Edit CSS...", ImVec2(160,0))) OpenCssEditor(e);ImGui::SameLine();ImGui::TextDisabled("%d chars",(int)e.styleCss.size());if(ImGui::Button("Edit Text CSS...", ImVec2(160,0))) OpenCssEditor(e, true);ImGui::SameLine();ImGui::TextDisabled("%d chars",(int)e.textStyleCss.size());ImGui::SeparatorText("Text Layout");ImGui::Checkbox("Scale Font With Parent",&e.scaleWithParent);ImGui::Checkbox("Auto Fit",&e.autoFit);ImGui::SameLine();ImGui::Checkbox("Clip",&e.clip);ImGui::DragFloat("Min Font Size",&e.minFontSize,0.5f,6,96);ImGui::DragFloat("Line Height",&e.lineHeight,0.5f,0,200);InputTextStr("Text Align (left/center/right)",e.textAlign);InputTextStr("Vertical Align (top/middle/bottom)",e.textVerticalAlign);ImGui::DragFloat("Padding Left",&e.paddingLeft,0.5f,0,200);ImGui::DragFloat("Padding Right",&e.paddingRight,0.5f,0,200);ImGui::DragFloat("Padding Top",&e.paddingTop,0.5f,0,200);ImGui::DragFloat("Padding Bottom",&e.paddingBottom,0.5f,0,200);DrawTargetLinkInput(screen,e);}
    }
    if(g_ScreenIndex>=0&&g_ScreenIndex<(int)g_Layout.screens.size()&&g_ElementIndex>=0&&g_ElementIndex<(int)g_Layout.screens[g_ScreenIndex].elements.size()){
        auto& e=g_Layout.screens[g_ScreenIndex].elements[g_ElementIndex];
        if(ImGui::CollapsingHeader("Element Hotkey / Visibility")){
            ImGui::PushID("ElementHotkeyVisibility");
            int hk=FindHotkeyIndexForElement(e.id);
            if(hk<0){
                ImGui::TextDisabled("No element toggle key assigned.");
                if(ImGui::Button("Add Toggle Key For This Element")){
                    g_Layout.hotkeys.push_back({"M","ToggleElement","",e.id});
                    g_HotkeyIndex=(int)g_Layout.hotkeys.size()-1;
                }
            } else {
                auto& h=g_Layout.hotkeys[hk];
                InputTextStr("Key",h.key);
                DrawActionCombo("Action",h.action,false);
                DrawElementCombo("Target Element",h.targetElement);
                h.targetScreen.clear();
                if(ImGui::Button("Remove Element Key")){
                    g_Layout.hotkeys.erase(g_Layout.hotkeys.begin()+hk);
                    if(g_HotkeyIndex==hk)g_HotkeyIndex=-1;
                }
            }
            ImGui::TextDisabled("Example: M + ToggleElement hides/shows the selected Minimap element in game.");
            ImGui::PopID();
        }
    }
    if(g_ScreenIndex>=0&&g_ScreenIndex<(int)g_Layout.screens.size()&&g_ElementIndex>=0&&g_ElementIndex<(int)g_Layout.screens[g_ScreenIndex].elements.size()){
        auto& e=g_Layout.screens[g_ScreenIndex].elements[g_ElementIndex];
        if(e.type=="SkillBar"&&ImGui::CollapsingHeader("Skill Bar",ImGuiTreeNodeFlags_DefaultOpen)){
            int pages=std::clamp(ReadCssInt(e.styleCss,"skill-pages",8),1,8);
            ImGui::Text("Total Pages");
            for(int option=1; option<=8; ++option){
                if(option>1) ImGui::SameLine();
                bool selected = pages == option;
                std::string label = std::to_string(option);
                if(ImGui::RadioButton(label.c_str(), selected)) pages = option;
            }
            SetCssInt(e.styleCss,"skill-pages",pages);
            ImGui::Text("Keyboard: F1-F%d selects page", pages);
            if(ImGui::Button("Create 10 Slots + Page Buttons", ImVec2(-1,0)))
                CreateSkillBarControls(e);
            ImGui::TextDisabled("Parent Id bagli cocuklar bu SkillBar ile birlikte tasinir ve oransal olceklenir.");
        }
        if(e.type=="SkillSlot"&&ImGui::CollapsingHeader("Skill Slot",ImGuiTreeNodeFlags_DefaultOpen)){
            int slot=std::clamp(ReadCssInt(e.styleCss,"skill-slot",1),1,10);
            if(ImGui::DragInt("Slot Index",&slot,1,1,10)) SetCssInt(e.styleCss,"skill-slot",slot);
            ImGui::TextDisabled("Slot 10 is rendered as key 0.");
        }
        if((e.type=="SkillPageButton"||e.type=="SkillPageChanger")&&ImGui::CollapsingHeader("Skill Page Changer",ImGuiTreeNodeFlags_DefaultOpen)){
            int page=std::clamp(ReadCssInt(e.styleCss,"skill-page",1),1,8);
            if(ImGui::DragInt("Page",&page,1,1,8)) SetCssInt(e.styleCss,"skill-page",page);
            if(e.onClickAction.empty()||e.onClickAction=="None") e.onClickAction="SetSkillPage";
            if(e.parentId.empty()) e.parentId="skill_bar";
            ImGui::TextDisabled("Shown as page number only. F1 shows 1, F2 shows 2, etc.");
        }
    }
    if(g_HotkeyIndex>=0&&g_HotkeyIndex<(int)g_Layout.hotkeys.size()){ auto& h=g_Layout.hotkeys[g_HotkeyIndex]; if(ImGui::CollapsingHeader("Hotkey",ImGuiTreeNodeFlags_DefaultOpen)){ImGui::PushID("SelectedHotkeyEditor");InputTextStr("Key",h.key);DrawActionCombo("Action",h.action,false);DrawHotkeyTarget(h);if(ImGui::Button("Delete Hotkey")){g_Layout.hotkeys.erase(g_Layout.hotkeys.begin()+g_HotkeyIndex);g_HotkeyIndex=-1;}ImGui::PopID();} }
    ImGui::End();
    DrawCssEditorModal();
}

int WINAPI WinMain(HINSTANCE hInst,HINSTANCE,LPSTR,int) {
    WNDCLASSEX wc{sizeof(wc),CS_CLASSDC,WndProc,0,0,hInst,nullptr,nullptr,nullptr,nullptr,L"HomecUIEditorImGui",nullptr}; RegisterClassEx(&wc);
    g_hWnd=CreateWindow(wc.lpszClassName,L"Homec UI Editor - ImGui",WS_OVERLAPPEDWINDOW,100,100,1500,900,nullptr,nullptr,hInst,nullptr);
    if(!CreateDeviceD3D(g_hWnd)){CleanupDeviceD3D();UnregisterClass(wc.lpszClassName,hInst);return 1;}
    ShowWindow(g_hWnd,SW_SHOWDEFAULT); UpdateWindow(g_hWnd); CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    IMGUI_CHECKVERSION(); ImGui::CreateContext(); ImGui::StyleColorsDark(); Style(); ImGui_ImplWin32_Init(g_hWnd); ImGui_ImplDX11_Init(g_Device.Get(),g_Context.Get());
    g_LayoutPath = DefaultLayoutPath();
    if(!LoadLayout(g_LayoutPath)) NewLayout();
    MSG msg{}; while(msg.message!=WM_QUIT){ if(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessage(&msg);continue;} ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::NewFrame(); DrawUI(); ImGui::Render(); float clear[4]={0.08f,0.09f,0.11f,1}; g_Context->OMSetRenderTargets(1,g_RTV.GetAddressOf(),nullptr); g_Context->ClearRenderTargetView(g_RTV.Get(),clear); ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData()); g_SwapChain->Present(1,0); }
    ImGui_ImplDX11_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext(); CleanupDeviceD3D(); CoUninitialize(); if(g_hWnd) DestroyWindow(g_hWnd); UnregisterClass(wc.lpszClassName,hInst); return 0;
}
