#include "ui/settings/application_theme_settings.h"

#include "config/color_spec.h"
#include "render/scene/input_area.h"
#include "theme/fixed_palette_json.h"
#include "ui/builders.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/glyph.h"
#include "ui/controls/label.h"
#include "ui/controls/select.h"
#include "ui/controls/separator.h"
#include "ui/controls/standard_toggle.h"
#include "ui/settings_layout.h"
#include "ui/style.h"
#include "ui/typography.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace ui {

  namespace {
    std::string roleDisplayLabel(std::string_view token) {
      std::string label(token);
      std::ranges::replace(label, '_', ' ');
      if (!label.empty()) {
        label.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(label.front())));
      }
      return label;
    }

    bool shouldShowRow(const ApplicationThemeSettingsProps& props, std::string_view key) {
      return !props.matchesFilter || props.matchesFilter(key);
    }

    void addColorRoleRow(
        Flex& parent,
        const ApplicationThemeSettingsProps& props,
        const ColorRoleToken& entry
    ) {
      const auto role = entry.role;
      const auto it = props.overrides.colorOverrides.find(role);
      const bool hasOverride = it != props.overrides.colorOverrides.end();
      const ColorSpec current = hasOverride ? fixedColorSpec(it->second) : colorSpecFromRole(role);

      std::vector<std::string> labels;
      std::vector<ColorSpec> swatches;
      std::size_t selected = 0;

      for (const auto& [candidateRole, token] : kColorRoleTokens) {
        if (!hasOverride && current.role == candidateRole) {
          selected = labels.size();
        }
        labels.emplace_back(token);
        swatches.push_back(colorSpecFromRole(candidateRole));
      }
      const std::size_t fixedIndex = labels.size();
      if (hasOverride) {
        selected = fixedIndex;
        labels.push_back(colorSpecToConfigString(current));
        swatches.push_back(current);
      }
      const std::size_t customIndex = labels.size();
      labels.emplace_back("Custom");
      swatches.push_back(clearColorSpec());

      auto select = ui::select({
          .options = std::move(labels),
          .selectedIndex = selected,
          .fontSize = Style::fontSizeBody * props.scale,
          .controlHeight = Style::controlHeight * props.scale,
          .glyphSize = Style::fontSizeBody * props.scale,
          .optionIndicators = std::move(swatches),
          .notifyOnReselect = true,
          .width = 190.0F * props.scale,
      });
      for (const auto& child : select->children()) {
        if (auto* area = dynamic_cast<InputArea*>(child.get())) {
          area->setTabFocusKey("palette-colour:theme:colors:" + std::string(entry.token));
          break;
        }
      }
      const std::string title = roleDisplayLabel(entry.token);
      select->setOnSelectionChanged(
          [control = select.get(),
           selected,
           current,
           hasOverride,
           fixedIndex,
           customIndex,
           role,
           pickerTitle = "Edit " + title,
           pick = props.pickColor,
           onChange = props.onColorOverrideChanged](std::size_t index, std::string_view) {
            if (index == customIndex || (hasOverride && index == fixedIndex)) {
              control->setSelectedIndexSilently(selected);
              if (pick && onChange) {
                pick(pickerTitle, resolveColorSpec(current), [role, onChange](Color color) {
                  onChange(role, color);
                });
              }
            } else if (index != selected && index < (hasOverride ? fixedIndex : customIndex)) {
              if (onChange) {
                const auto spec = colorSpecFromRole(kColorRoleTokens[index].role);
                onChange(role, resolveColorSpec(spec));
              }
            }
          }
      );

      makeSettingsRow(
          parent,
          SettingsRowProps{
              .title = title,
              .control = std::move(select),
              .scale = props.scale,
              .showReset = hasOverride && static_cast<bool>(props.onColorOverrideReset),
              .onReset = hasOverride && props.onColorOverrideReset
                  ? std::function<void()>([role, reset = props.onColorOverrideReset] {
                      reset(role);
                    })
                  : nullptr,
              .titleWeight = typographyStyle(TypographyRole::Body, props.scale).fontWeight,
              .justify = FlexJustify::SpaceBetween,
              .labelIndent = 12.0F,
              .textGap = Style::spaceXs,
              .controlsGap = Style::spaceSm,
              .rowGap = Style::spaceXs,
              .paddingV = 2.0F,
              .minHeight = Style::controlHeight,
          }
      );
    }

  } // namespace

  const ApplicationThemePaletteGroup&
  applicationThemePaletteGroup(std::string_view roleToken) noexcept {
    if (roleToken.starts_with("on_")) {
      roleToken.remove_prefix(3);
    }
    const auto family = roleToken.substr(0, roleToken.find('_'));
    const auto* const it = std::ranges::find_if(
        kApplicationThemePaletteGroups,
        [family](const ApplicationThemePaletteGroup& group) {
          return group.prefix == family || group.prefix.empty();
        }
    );
    return *it;
  }

  void addApplicationThemeSettingsRows(Flex& cardBody, const ApplicationThemeSettingsProps& props) {
    const float scale = props.scale;
    const auto bodyWeight = typographyStyle(TypographyRole::Body, scale).fontWeight;

    // 1. Inherit Nythera Shell appearance
    const bool inherit = props.overrides.inheritShellTheme;
    if (shouldShowRow(props, "theme.inherit_shell") && (!props.modifiedOnly || !inherit)) {
      auto toggle = makeSettingsToggle({
          .checked = inherit,
          .onChange = props.onInheritShellChanged,
      });
      makeSettingsRow(
          cardBody,
          SettingsRowProps{
              .title = "Inherit Nythera Shell appearance",
              .subtitle = props.applicationName + " overrides apply on top.",
              .control = std::move(toggle),
              .scale = scale,
              .showReset = !inherit && static_cast<bool>(props.onInheritShellChanged),
              .onReset = !inherit && props.onInheritShellChanged
                  ? std::function<void()>([cb = props.onInheritShellChanged] { cb(true); })
                  : nullptr,
              .titleWeight = bodyWeight,
              .justify = FlexJustify::SpaceBetween,
              .textGap = Style::spaceXs,
              .controlsGap = Style::spaceSm,
              .rowGap = Style::spaceXs,
              .paddingV = 2.0F,
              .minHeight = Style::controlHeight,
          }
      );
    }

    // 2. Theme mode override (Inherit / Dark / Light / Auto when inheriting; Dark / Light / Auto
    // when standalone)
    const bool hasModeOverride = props.overrides.modeOverride.has_value();
    if (shouldShowRow(props, "theme.mode") && (!props.modifiedOnly || hasModeOverride)) {
      std::vector<std::string> options;
      std::vector<std::optional<ThemeMode>> values;
      if (inherit) {
        options.emplace_back("Inherit / default");
        values.emplace_back(std::nullopt);
      }
      options.emplace_back("Dark");
      values.emplace_back(ThemeMode::Dark);
      options.emplace_back("Light");
      values.emplace_back(ThemeMode::Light);
      options.emplace_back("Auto");
      values.emplace_back(ThemeMode::Auto);

      std::size_t selectedIndex = 0;
      if (hasModeOverride) {
        for (std::size_t i = 0; i < values.size(); ++i) {
          if (values[i] == props.overrides.modeOverride) {
            selectedIndex = i;
            break;
          }
        }
      }

      auto select = ui::select({
          .options = std::move(options),
          .selectedIndex = selectedIndex,
          .fontSize = Style::fontSizeCaption * scale,
          .controlHeight = Style::controlHeightSm * scale,
          .width = 195.0F * scale,
          .onSelectionChanged =
              [values, onChange = props.onModeOverrideChanged](std::size_t i, std::string_view) {
                if (onChange && i < values.size()) {
                  onChange(values[i]);
                }
              },
      });
      makeSettingsRow(
          cardBody,
          SettingsRowProps{
              .title = "Theme mode",
              .subtitle = inherit ? "Override the inherited light, dark or automatic mode."
                                  : "Choose light, dark or automatic day/night mode.",
              .control = std::move(select),
              .scale = scale,
              .showReset = hasModeOverride && static_cast<bool>(props.onModeOverrideChanged),
              .onReset = hasModeOverride && props.onModeOverrideChanged
                  ? std::function<void()>([cb = props.onModeOverrideChanged] { cb(std::nullopt); })
                  : nullptr,
              .titleWeight = bodyWeight,
              .justify = FlexJustify::SpaceBetween,
              .textGap = Style::spaceXs,
              .controlsGap = Style::spaceSm,
              .rowGap = Style::spaceXs,
              .paddingV = 2.0F,
              .minHeight = Style::controlHeight,
          }
      );
    }

    // 3. Custom theme file (Import / Export / Reset)
    const auto& currentFile = props.overrides.themeFile;
    if (shouldShowRow(props, "theme.theme_file") && (!props.modifiedOnly || !currentFile.empty())) {
      auto themeActions = std::make_unique<Flex>();
      themeActions->setGap(Style::spaceXs * scale);
      themeActions->addChild(
          ui::button({
              .text = "Import…",
              .onClick = [choose = props.chooseFile,
                          onChange = props.onThemeFileChanged,
                          status = props.showStatus,
                          title = props.importTitle] {
                if (!choose) {
                  return;
                }
                choose(
                    /*saveMode=*/false,
                    {"json"},
                    {},
                    title,
                    [onChange, status](const std::filesystem::path& path) {
                      if (!nythera::theme::parseUiPaletteFile(path)) {
                        if (status) {
                          status("The selected file is not a supported Nythera palette", true);
                        }
                        return;
                      }
                      if (onChange) {
                        onChange(path);
                      }
                    }
                );
              },
          })
      );
      themeActions->addChild(
          ui::button({
              .text = "Export…",
              .onClick = [choose = props.chooseFile,
                          save = props.onExportTheme,
                          status = props.showStatus,
                          defaultName = props.defaultExportFilename,
                          title = props.exportTitle] {
                if (!choose) {
                  return;
                }
                choose(
                    /*saveMode=*/true,
                    {"json"},
                    defaultName,
                    title,
                    [save, status](const std::filesystem::path& path) {
                      std::string error;
                      const bool ok = save && save(path, error);
                      if (status) {
                        status(
                            ok ? "Theme exported"
                               : (error.empty() ? "Could not export the theme" : error),
                            !ok
                        );
                      }
                    }
                );
              },
          })
      );
      makeSettingsRow(
          cardBody,
          SettingsRowProps{
              .title = "Custom theme file",
              .subtitle = currentFile.empty() ? "Use a Nythera palette JSON file."
                                              : currentFile.filename().string(),
              .control = std::move(themeActions),
              .scale = scale,
              .showReset = !currentFile.empty() && static_cast<bool>(props.onThemeFileReset),
              .onReset = props.onThemeFileReset,
              .titleWeight = bodyWeight,
              .justify = FlexJustify::SpaceBetween,
              .textGap = Style::spaceXs,
              .controlsGap = Style::spaceSm,
              .rowGap = Style::spaceXs,
              .paddingV = 2.0F,
              .minHeight = Style::controlHeight,
          }
      );
    }
  }

  void
  addApplicationThemeColorOverrideRows(Flex& cardBody, const ApplicationThemeSettingsProps& props) {
    const float scale = props.scale;
    const bool hasOverrides = !props.overrides.colorOverrides.empty();

    if (!props.modifiedOnly || hasOverrides) {
      cardBody.addChild(
          ui::row(
              {.justify = FlexJustify::End},
              ui::button({
                  .text = "Reset all colours",
                  .enabled = hasOverrides && static_cast<bool>(props.onClearAllColorOverrides),
                  .onClick = props.onClearAllColorOverrides,
              })
          )
      );
    }

    bool firstVisibleGroup = true;
    for (const auto& group : kApplicationThemePaletteGroups) {
      const bool groupHasVisibleRow =
          std::ranges::any_of(kColorRoleTokens, [&](const ColorRoleToken& entry) {
            if (&applicationThemePaletteGroup(entry.token) != &group) {
              return false;
            }
            if (props.modifiedOnly && !props.overrides.colorOverrides.contains(entry.role)) {
              return false;
            }
            return shouldShowRow(props, "theme.colors." + std::string(entry.token));
          });
      if (!groupHasVisibleRow) {
        continue;
      }

      const std::string groupId = "Colour overrides:" + std::string(group.title);
      const bool expanded =
          !props.disclosureState || props.disclosureState->isExpanded(props.scopeKey, groupId);

      auto header = std::make_unique<Flex>();
      header->setAlign(FlexAlign::Center);
      header->setGap(Style::spaceSm * scale);
      header->setPadding(
          (firstVisibleGroup ? 0.0F
                             : (2.0F * Style::spaceSm + 2.0F * Style::spaceXs + Style::borderWidth))
              * scale,
          0.0F
      );
      auto title = std::make_unique<Label>();
      title->setText(group.title);
      title->setFontSize(Style::fontSizeBody * scale);
      title->setFontWeight(FontWeight::Bold);
      title->setColor(colorSpecFromRole(ColorRole::OnSurface));
      title->setFlexGrow(1.0F);
      header->addChild(std::move(title));

      auto chevron = std::make_unique<Glyph>();
      chevron->setGlyph(expanded ? "chevron-down" : "chevron-right");
      chevron->setGlyphSize(Style::fontSizeBody * scale);
      chevron->setColor(colorSpecFromRole(ColorRole::OnSurfaceVariant));
      header->addChild(std::move(chevron));

      Flex* body = nullptr;
      auto bodyNode =
          ui::column({.out = &body, .align = FlexAlign::Stretch, .gap = Style::spaceSm * scale});
      for (const auto& entry : kColorRoleTokens) {
        if (&applicationThemePaletteGroup(entry.token) != &group) {
          continue;
        }
        if (props.modifiedOnly && !props.overrides.colorOverrides.contains(entry.role)) {
          continue;
        }
        if (!shouldShowRow(props, "theme.colors." + std::string(entry.token))) {
          continue;
        }
        addColorRoleRow(*body, props, entry);
      }
      body->setVisible(expanded);
      body->setParticipatesInLayout(expanded);

      if (props.disclosureState) {
        class ClickableHeader final : public Flex {
        public:
          ClickableHeader(std::unique_ptr<Flex> content, std::unique_ptr<InputArea> hitArea)
              : m_content(static_cast<Flex*>(addChild(std::move(content)))),
                m_hitArea(static_cast<InputArea*>(addChild(std::move(hitArea)))) {
            m_hitArea->setParticipatesInLayout(false);
          }

        protected:
          void doArrange(Renderer& renderer, const LayoutRect& rect) override {
            Flex::doArrange(renderer, rect);
            m_hitArea->setPosition(0.0F, 0.0F);
            m_hitArea->setSize(rect.width, rect.height);
          }

        private:
          Flex* m_content = nullptr;
          InputArea* m_hitArea = nullptr;
        };

        auto hit = std::make_unique<InputArea>();
        hit->setFocusable(true);
        hit->setOnClick([disclosure = props.disclosureState,
                         scope = props.scopeKey,
                         groupId,
                         onChanged = props.onDisclosureChanged](const InputArea::PointerData&) {
          disclosure->toggle(scope, groupId);
          if (onChanged) {
            onChanged();
          }
        });
        auto wrapper = std::make_unique<Flex>();
        wrapper->setDirection(FlexDirection::Vertical);
        wrapper->setAlign(FlexAlign::Stretch);
        wrapper->addChild(std::make_unique<ClickableHeader>(std::move(header), std::move(hit)));
        auto rule = std::make_unique<Separator>();
        constexpr float kGroupRuleOpacity = 0.42F;
        rule->setColor(colorSpecFromRole(ColorRole::OutlineVariant, kGroupRuleOpacity));
        wrapper->addChild(std::move(rule));
        cardBody.addChild(std::move(wrapper));
      } else {
        cardBody.addChild(std::move(header));
        auto rule = std::make_unique<Separator>();
        constexpr float kGroupRuleOpacity = 0.42F;
        rule->setColor(colorSpecFromRole(ColorRole::OutlineVariant, kGroupRuleOpacity));
        cardBody.addChild(std::move(rule));
      }

      cardBody.addChild(std::move(bodyNode));
      firstVisibleGroup = false;
    }
  }

  std::vector<SettingsSearchEntry> makeApplicationThemeSearchEntries(
      const std::string& categoryId,
      const std::string& categoryLabel,
      const std::string& themeGroupId,
      const std::string& themeGroupLabel,
      const std::string& colorsGroupId,
      const std::string& colorsGroupLabel
  ) {
    std::vector<SettingsSearchEntry> entries;
    entries.push_back({
        .categoryId = categoryId,
        .categoryLabel = categoryLabel,
        .groupId = themeGroupId,
        .groupLabel = themeGroupLabel,
        .settingKey = "theme.inherit_shell",
        .title = "Inherit Nythera Shell appearance",
        .subtitle = "Follow the shared Shell palette and theme mode",
        .keywords = "theme inherit shell appearance palette sync",
    });
    entries.push_back({
        .categoryId = categoryId,
        .categoryLabel = categoryLabel,
        .groupId = themeGroupId,
        .groupLabel = themeGroupLabel,
        .settingKey = "theme.mode",
        .title = "Theme mode",
        .subtitle = "Light, dark or automatic day/night mode",
        .keywords = "theme mode light dark auto day night schedule",
    });
    entries.push_back({
        .categoryId = categoryId,
        .categoryLabel = categoryLabel,
        .groupId = themeGroupId,
        .groupLabel = themeGroupLabel,
        .settingKey = "theme.theme_file",
        .title = "Custom theme file",
        .subtitle = "Import or export a Nythera palette JSON file",
        .keywords = "theme file import export json custom palette",
    });
    entries.push_back({
        .categoryId = categoryId,
        .categoryLabel = categoryLabel,
        .groupId = colorsGroupId,
        .groupLabel = colorsGroupLabel,
        .settingKey = "theme.colors",
        .title = "Colour overrides",
        .subtitle = "Override individual palette colour roles",
        .keywords = "color colour override palette primary secondary surface accent",
    });
    for (const auto& entry : kColorRoleTokens) {
      entries.push_back({
          .categoryId = categoryId,
          .categoryLabel = categoryLabel,
          .groupId = colorsGroupId,
          .groupLabel = colorsGroupLabel,
          .settingKey = "theme.colors." + std::string(entry.token),
          .title = roleDisplayLabel(entry.token),
          .keywords = "color colour palette role " + std::string(entry.token),
      });
    }
    return entries;
  }

} // namespace ui
