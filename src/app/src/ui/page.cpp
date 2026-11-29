#include "app/ui/page.hpp"

#include "app/ui/theme.hpp"
#include "app/ui/widgets.hpp"

#ifdef HAVE_IMGUI
#include "imgui_internal.h"

#include <cstdio>
#endif

namespace aion2::app::ui {

#ifdef HAVE_IMGUI

namespace {

/// A tab's label with or without its icon. The part after ### is its id, the same
/// either way.
void tab_label(char* out, size_t size, const PageTab& tab, bool with_icon) {
    if (with_icon && tab.icon != nullptr) {
        std::snprintf(out, size, "%s  %s###%s", tab.icon, tab.label, tab.label);
    } else {
        std::snprintf(out, size, "%s###%s", tab.label, tab.label);
    }
}

/// The width the tab bar lays its tabs out in, as TabBarLayout() adds them up.
float tabs_width(const PageTab* tabs, size_t count, bool with_icons) {
    float width = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        char label[128];
        tab_label(label, sizeof(label), tabs[i], with_icons);
        width += ImGui::TabItemCalcSize(label, false).x;
    }
    return width + ImGui::GetStyle().ItemInnerSpacing.x * static_cast<float>(count - 1);
}

} // namespace

void render_tabs(const char* id, const PageTab* tabs, size_t count, int select) {
    if (tabs == nullptr || count == 0) return;

    // ImGui's default fitting shrinks tabs that do not fit and clips their labels.
    // Drop the icons first, then scroll.
    const float avail = ImGui::GetContentRegionAvail().x;
    const bool with_icons = tabs_width(tabs, count, true) <= avail;
    const bool fits = with_icons || tabs_width(tabs, count, false) <= avail;
    if (!ImGui::BeginTabBar(id, fits ? ImGuiTabBarFlags_None : ImGuiTabBarFlags_FittingPolicyScroll)) return;

    const ImGuiTabBar* bar = ImGui::GetCurrentTabBar();
    for (size_t i = 0; i < count; ++i) {
        char label[128];
        tab_label(label, sizeof(label), tabs[i], with_icons);
        const ImGuiTabItemFlags flags = static_cast<int>(i) == select ? ImGuiTabItemFlags_SetSelected : 0;
        // The open tab's label is lit and the others are muted, so it has to be known
        // before the tab draws. The bar takes its next selection as it lays itself out,
        // in the first tab's call; until then the next one is the one to go by. A new
        // bar opens its first tab.
        const ImGuiID open_id = bar->NextSelectedTabId != 0 ? bar->NextSelectedTabId : bar->SelectedTabId;
        const bool open = open_id != 0 ? open_id == ImGui::GetID(label) : i == 0;
        // The tabs have no fill: the open one is underlined below. TabActive is also the
        // bar's separator, drawn by BeginTabBar in the theme's colour, so it is cleared
        // for the tabs alone.
        ImGui::PushStyleColor(ImGuiCol_Text, v4(open ? colors::TextPrimary : colors::TextMuted));
        ImGui::PushStyleColor(ImGuiCol_TabActive, v4(colors::with_alpha(colors::Canvas, 0.0f)));
        ImGui::PushStyleColor(ImGuiCol_TabUnfocusedActive, v4(colors::with_alpha(colors::Canvas, 0.0f)));
        const bool visible = ImGui::BeginTabItem(label, nullptr, flags);
        ImGui::PopStyleColor(3);
        if (visible) {
            // The item is the tab itself. Clipped to where the bar shows tabs, as a
            // scrolling bar clips them.
            const ImVec2 tab_min = ImGui::GetItemRectMin();
            const ImVec2 tab_max = ImGui::GetItemRectMax();
            const float inset = m(4.0f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(ImVec2(bar->ScrollingRectMinX, bar->BarRect.Min.y),
                             ImVec2(bar->ScrollingRectMaxX, bar->BarRect.Max.y), true);
            dl->AddRectFilled(ImVec2(tab_min.x + inset, tab_max.y - m(2.0f)), ImVec2(tab_max.x - inset, tab_max.y),
                              colors::Accent, m(1.0f));
            dl->PopClipRect();

            ImGui::Dummy(ImVec2(0.0f, m(4.0f)));
            tabs[i].body();
            ImGui::EndTabItem();
        }
    }
    ImGui::EndTabBar();
}

void begin_settings_card(const char* id, const char* icon, const char* label, uint32_t accent) {
    CardOptions opts{};
    opts.auto_height = true;
    begin_card(id, ImVec2(0.0f, 0.0f), opts);
    section_header(icon, label, accent);
}

void end_settings_card() { end_card(); }

void render_settings_grid(const SettingsSection* sections, size_t count) {
    if (sections == nullptr || count == 0) return;

    // One scrolling region for the whole grid: two columns that each scrolled on
    // their own hid half the page behind a second scrollbar.
    ImGui::BeginChild("##SettingsGrid", ImVec2(0.0f, fill_h(0.0f)), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    const int columns = grid_columns(2, metrics::GridMinCol);
    if (columns == 1) {
        for (size_t i = 0; i < count; ++i) {
            if (i > 0) ImGui::Dummy(ImVec2(0.0f, m(metrics::Gutter)));
            sections[i].body();
        }
        ImGui::EndChild();
        return;
    }

    // Sections alternate between the columns rather than filling the left one
    // first, so a long section does not leave the right column empty. Each column
    // is as tall as its cards and leaves the wheel to the region around it.
    const float col_w = split_w(columns);
    for (int col = 0; col < columns; ++col) {
        if (col > 0) ImGui::SameLine(0.0f, m(metrics::Gutter));
        char child_id[32];
        std::snprintf(child_id, sizeof(child_id), "##SettingsGridCol%d", col);
        ImGui::BeginChild(child_id, ImVec2(col_w, 0.0f), ImGuiChildFlags_AutoResizeY,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                              ImGuiWindowFlags_NoScrollWithMouse);
        bool first = true;
        for (size_t i = static_cast<size_t>(col); i < count; i += static_cast<size_t>(columns)) {
            if (!first) ImGui::Dummy(ImVec2(0.0f, m(metrics::Gutter)));
            first = false;
            sections[i].body();
        }
        // Room for the last card's shadow, which the column would clip.
        ImGui::Dummy(ImVec2(0.0f, m(4.0f)));
        ImGui::EndChild();
    }
    ImGui::EndChild();
}

#endif // HAVE_IMGUI

} // namespace aion2::app::ui
