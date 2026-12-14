#pragma once
#include "pwx/framebuffer.hpp"
#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pwx {
enum class UiIcon {
#define PWX_ICON(id,key,w,h) id,
#include "pwx/ui_icons.def"
#undef PWX_ICON
    Count
};
constexpr std::size_t kUiIconCount=static_cast<std::size_t>(UiIcon::Count);
constexpr std::size_t kMaxUiThemeBytes=64*1024;
struct UiIconSpec {std::string_view name;int width,height;};
inline constexpr std::array<UiIconSpec,kUiIconCount> kUiIconSpecs{{
#define PWX_ICON(id,key,w,h) {key,w,h},
#include "pwx/ui_icons.def"
#undef PWX_ICON
}};
class UiTheme {
public:
    SpriteView view(UiIcon icon) const noexcept;
private:
    friend std::unique_ptr<UiTheme> parseUiTheme(std::string_view,std::string&);
    std::array<std::vector<Shade>,kUiIconCount> pixels_;
};
// Theme is device-local and has no effect on a walk/session/checkpoint.
std::unique_ptr<UiTheme> parseUiTheme(std::string_view json,std::string& error);
void drawUiIcon(Framebuffer& out,UiIcon icon,int x,int y) noexcept;
// Dynamic trainer/route text uses an independent readable LCD font.
void drawLcdName(Framebuffer& out,int x,int y,std::string_view name) noexcept;
// 16-pixel message rows join without an internal rule for two-row panels.
void drawLcdPanel(Framebuffer& out,int y,std::string_view text,bool top=true,bool bottom=true) noexcept;
void drawLcdMessagePanel(Framebuffer& out,int y,UiIcon icon,bool top=true,bool bottom=true) noexcept;
void drawLcdItemPanel(Framebuffer& out,int y,std::string_view name,bool top=true,bool bottom=true) noexcept;
// Authorable original fallback template in the exact runtime format.
std::string defaultUiThemeJson();
}
