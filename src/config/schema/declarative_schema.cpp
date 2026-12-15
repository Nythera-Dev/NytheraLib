#include "config/schema/declarative_schema.h"

#include "config/application_paths.h"
#include "config/schema/diagnostics.h"
#include "core/files/date_format_validation.h"
#include "core/files/resource_paths.h"
#include "render/core/color.h"
#include "render/core/color_role.h"
#include "util/string_utils.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <utility>

namespace nythera::config {

  namespace {
    namespace fs = std::filesystem;

    enum class FieldKind : std::uint8_t {
      Bool,
      Int,
      Number,
      Enum,
      String,
      Path,
      StrftimeFormat,
      HexColor,
      StringArray,
      CsvNumberList,
      CsvTogglePermutation,
      TableMap,
    };

    enum class MapKeyRule : std::uint8_t {
      NonEmpty,
      PaletteRole,
      LiteralOrNormalizedAbsolutePath,
    };

    struct FieldSpec {
      std::string name;
      std::string category;
      bool resettable = true;
      FieldKind kind = FieldKind::String;

      // Numeric bounds / discrete int set
      std::optional<double> minNumber;
      std::optional<double> maxNumber;
      std::vector<std::int64_t> intOneOf;

      // Enum / string / path
      std::vector<std::string> enumValues;
      bool nonEmptyTrimmed = false;
      std::optional<std::size_t> maxLength;
      bool allowEmptyPath = false;
      bool requireAbsolutePath = true;

      // csv_number_list
      std::vector<std::size_t> allowedCounts;
      std::vector<std::size_t> zeroAllowedIndices;

      // csv_toggle_permutation
      std::vector<std::string> tokens;
      std::size_t legacyTokenCount = 0;
      std::string optionalPrefix = "-";
      std::vector<std::string> requiredVisible;
      std::vector<std::string> requiredHidden;

      // table_map
      MapKeyRule mapKeyRule = MapKeyRule::NonEmpty;
      std::vector<std::string> allowedLiterals;
      std::shared_ptr<FieldSpec> valueType;
      std::vector<std::string> fieldRefs;
      std::vector<FieldSpec> valueFields;
      std::vector<std::string> requiredKeys;
    };

    struct SectionSpec {
      std::string name;
      std::vector<FieldSpec> fields;
      std::unordered_map<std::string, std::size_t> fieldIndex;
    };

    bool validHexColor(std::string_view text) {
      if (text.empty() || text.front() != '#')
        return false;
      if (text.size() != 4 && text.size() != 5 && text.size() != 7 && text.size() != 9)
        return false;
      try {
        (void)hex(text.substr(0, text.find_last_not_of(" \t\r\n\f\v") + 1));
        return true;
      } catch (const std::exception&) {
        return false;
      }
    }

    bool validCsvNumberList(std::string_view text, const FieldSpec& spec) {
      std::size_t count = 0;
      const std::size_t maxCount =
          spec.allowedCounts.empty() ? 64 : *std::ranges::max_element(spec.allowedCounts);
      while (count < maxCount) {
        const auto comma = text.find(',');
        const auto token = text.substr(0, comma);
        if (token.empty())
          return false;
        const std::size_t index = count++;
        float value = 0.0F;
        const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), value);
        if (error != std::errc{} || end != token.data() + token.size() || !std::isfinite(value))
          return false;
        if (spec.minNumber && static_cast<double>(value) < *spec.minNumber)
          return false;
        if (spec.maxNumber && static_cast<double>(value) > *spec.maxNumber)
          return false;
        if (value == 0.0F && !std::ranges::contains(spec.zeroAllowedIndices, index))
          return false;
        if (comma == std::string_view::npos)
          return spec.allowedCounts.empty() || std::ranges::contains(spec.allowedCounts, count);
        text.remove_prefix(comma + 1);
      }
      return false;
    }

    bool validCsvTogglePermutation(std::string_view text, const FieldSpec& spec) {
      if (spec.tokens.empty())
        return false;
      std::vector<bool> seen(spec.tokens.size(), false);
      std::vector<bool> visibleState(spec.tokens.size(), false);
      for (std::size_t i = 0; i < spec.tokens.size(); ++i) {
        const auto comma = text.find(',');
        auto token = text.substr(0, comma);
        bool visible = true;
        if (!spec.optionalPrefix.empty() && token.starts_with(spec.optionalPrefix)) {
          visible = false;
          token.remove_prefix(spec.optionalPrefix.size());
        }
        const auto found = std::ranges::find(spec.tokens, token);
        if (found == spec.tokens.end()
            || (comma != std::string_view::npos && i + 1 == spec.tokens.size())) {
          return false;
        }
        const auto idx = static_cast<std::size_t>(found - spec.tokens.begin());
        if (seen[idx])
          return false;
        seen[idx] = true;
        visibleState[idx] = visible;
        if (comma == std::string_view::npos) {
          if (i + 1 != spec.tokens.size()
              && (i + 1 != spec.legacyTokenCount
                  || !std::ranges::all_of(
                      seen.begin(),
                      seen.begin() + static_cast<std::ptrdiff_t>(i + 1),
                      [](bool value) { return value; }
                  )))
            return false;
          break;
        }
        text.remove_prefix(comma + 1);
      }
      for (const auto& req : spec.requiredVisible) {
        const auto it = std::ranges::find(spec.tokens, req);
        if (it == spec.tokens.end()
            || !visibleState[static_cast<std::size_t>(it - spec.tokens.begin())])
          return false;
      }
      for (const auto& req : spec.requiredHidden) {
        const auto it = std::ranges::find(spec.tokens, req);
        if (it == spec.tokens.end()
            || visibleState[static_cast<std::size_t>(it - spec.tokens.begin())])
          return false;
      }
      return true;
    }

    bool validScalarField(const FieldSpec& spec, const toml::node& node) {
      switch (spec.kind) {
      case FieldKind::Bool:
        return node.is_boolean();
      case FieldKind::Int: {
        const auto value = node.value_exact<std::int64_t>();
        if (!value)
          return false;
        if (!spec.intOneOf.empty())
          return std::ranges::contains(spec.intOneOf, *value);
        if (spec.minNumber && static_cast<double>(*value) < *spec.minNumber)
          return false;
        if (spec.maxNumber && static_cast<double>(*value) > *spec.maxNumber)
          return false;
        return true;
      }
      case FieldKind::Number: {
        const auto value = node.value<double>();
        if (!value || !std::isfinite(*value))
          return false;
        if (spec.minNumber && *value < *spec.minNumber)
          return false;
        if (spec.maxNumber && *value > *spec.maxNumber)
          return false;
        return true;
      }
      case FieldKind::Enum: {
        const auto value = node.value_exact<std::string_view>();
        return value && std::ranges::contains(spec.enumValues, *value);
      }
      case FieldKind::String: {
        const auto value = node.value_exact<std::string_view>();
        if (!value)
          return false;
        if (spec.nonEmptyTrimmed && StringUtils::trim(*value).empty())
          return false;
        if (spec.maxLength && value->size() > *spec.maxLength)
          return false;
        return true;
      }
      case FieldKind::Path: {
        const auto value = node.value_exact<std::string_view>();
        if (!value)
          return false;
        if (value->empty())
          return spec.allowEmptyPath;
        return !spec.requireAbsolutePath || fs::path(*value).is_absolute();
      }
      case FieldKind::StrftimeFormat: {
        const auto value = node.value_exact<std::string_view>();
        return value && nythera::files::isValidCustomDateFormat(*value);
      }
      case FieldKind::HexColor: {
        const auto value = node.value_exact<std::string_view>();
        return value && validHexColor(*value);
      }
      case FieldKind::StringArray: {
        const auto* array = node.as_array();
        return array && (array->empty() || array->is_homogeneous(toml::node_type::string));
      }
      case FieldKind::CsvNumberList: {
        const auto value = node.value_exact<std::string_view>();
        return value && validCsvNumberList(*value, spec);
      }
      case FieldKind::CsvTogglePermutation: {
        const auto value = node.value_exact<std::string_view>();
        return value && validCsvTogglePermutation(*value, spec);
      }
      case FieldKind::TableMap:
        return false;
      }
      return false;
    }

    bool validMapKey(std::string_view key, const FieldSpec& spec) {
      switch (spec.mapKeyRule) {
      case MapKeyRule::NonEmpty:
        return !key.empty();
      case MapKeyRule::PaletteRole: {
        const auto normalized = StringUtils::toLower(StringUtils::trim(key));
        return std::ranges::any_of(kColorRoleTokens, [&](const auto& option) {
          return option.token == normalized;
        });
      }
      case MapKeyRule::LiteralOrNormalizedAbsolutePath: {
        if (std::ranges::contains(spec.allowedLiterals, key))
          return true;
        const fs::path directory(key);
        return directory.is_absolute()
            && directory.lexically_normal().native() == key
            && (directory == directory.root_path() || directory.has_filename());
      }
      }
      return false;
    }

    std::optional<ConfigKeyPath>
    validateTableMap(const SectionSpec& section, const FieldSpec& spec, const toml::node& node) {
      ConfigKeyPath base{section.name, spec.name};
      const auto* map = node.as_table();
      if (map == nullptr)
        return base;

      for (const auto& [entryKey, entryValue] : *map) {
        ConfigKeyPath entryPath = base;
        entryPath.emplace_back(entryKey.str());
        if (!validMapKey(entryKey.str(), spec))
          return entryPath;

        if (spec.valueType) {
          if (!validScalarField(*spec.valueType, entryValue))
            return entryPath;
          continue;
        }

        const auto* entryTable = entryValue.as_table();
        if (entryTable == nullptr)
          return entryPath;

        for (const auto& [k, v] : *entryTable) {
          const auto member = std::ranges::find(spec.valueFields, k.str(), &FieldSpec::name);
          if (member != spec.valueFields.end()) {
            if (validScalarField(*member, v))
              continue;
          } else if (std::ranges::contains(spec.fieldRefs, k.str())) {
            const auto it = section.fieldIndex.find(std::string(k.str()));
            if (it != section.fieldIndex.end() && validScalarField(section.fields[it->second], v))
              continue;
          }
          entryPath.emplace_back(k.str());
          return entryPath;
        }
        for (const auto& req : spec.requiredKeys) {
          if (!entryTable->contains(req))
            return entryPath;
        }
      }
      return std::nullopt;
    }

    const toml::node* findTomlPath(const toml::table& table, const ConfigKeyPath& path) {
      const toml::node* node = &table;
      for (const auto& key : path) {
        const auto* parent = node->as_table();
        if (!parent || !(node = parent->get(key)))
          return nullptr;
      }
      return node;
    }

    bool insertTomlDefault(
        toml::table& target,
        std::string_view key,
        const nlohmann::json& val,
        std::string& error
    ) {
      if (val.is_boolean()) {
        target.insert_or_assign(key, val.get<bool>());
        return true;
      }
      if (val.is_number_integer()) {
        target.insert_or_assign(key, val.get<std::int64_t>());
        return true;
      }
      if (val.is_number_float()) {
        target.insert_or_assign(key, val.get<double>());
        return true;
      }
      if (val.is_string()) {
        target.insert_or_assign(key, val.get<std::string>());
        return true;
      }
      if (val.is_array()) {
        toml::array arr;
        for (const auto& item : val) {
          if (!item.is_string()) {
            error = std::format("Default array for '{}' must contain only strings", key);
            return false;
          }
          arr.push_back(item.get<std::string>());
        }
        target.insert_or_assign(key, std::move(arr));
        return true;
      }
      error = std::format("Unsupported default value type for '{}'", key);
      return false;
    }

    bool parseFieldSpec(
        const nlohmann::json& obj,
        std::string name,
        FieldSpec& out,
        std::string& error
    ) {
      if (!obj.is_object()) {
        error = std::format("Field '{}' specification must be an object", name);
        return false;
      }
      out.name = std::move(name);
      if (const auto it = obj.find("category"); it != obj.end()) {
        if (!it->is_string()) {
          error = std::format("Field '{}' has non-string category", out.name);
          return false;
        }
        out.category = it->get<std::string>();
      }
      if (const auto it = obj.find("resettable"); it != obj.end()) {
        if (!it->is_boolean()) {
          error = std::format("Field '{}' has non-boolean resettable flag", out.name);
          return false;
        }
        out.resettable = it->get<bool>();
      }
      const auto typeIt = obj.find("type");
      if (typeIt == obj.end() || !typeIt->is_string()) {
        error = std::format("Field '{}' is missing string 'type'", out.name);
        return false;
      }
      const auto type = typeIt->get<std::string_view>();
      if (type == "bool") {
        out.kind = FieldKind::Bool;
      } else if (type == "int") {
        out.kind = FieldKind::Int;
      } else if (type == "number") {
        out.kind = FieldKind::Number;
      } else if (type == "enum") {
        out.kind = FieldKind::Enum;
      } else if (type == "string") {
        out.kind = FieldKind::String;
      } else if (type == "path") {
        out.kind = FieldKind::Path;
      } else if (type == "strftime_format") {
        out.kind = FieldKind::StrftimeFormat;
      } else if (type == "hex_color") {
        out.kind = FieldKind::HexColor;
      } else if (type == "string_array") {
        out.kind = FieldKind::StringArray;
      } else if (type == "csv_number_list") {
        out.kind = FieldKind::CsvNumberList;
      } else if (type == "csv_toggle_permutation") {
        out.kind = FieldKind::CsvTogglePermutation;
      } else if (type == "table_map") {
        out.kind = FieldKind::TableMap;
      } else {
        error = std::format("Field '{}' has unsupported type '{}'", out.name, type);
        return false;
      }

      if (const auto it = obj.find("min"); it != obj.end()) {
        if (!it->is_number()) {
          error = std::format("Field '{}' has non-numeric 'min'", out.name);
          return false;
        }
        out.minNumber = it->get<double>();
      }
      if (const auto it = obj.find("max"); it != obj.end()) {
        if (!it->is_number()) {
          error = std::format("Field '{}' has non-numeric 'max'", out.name);
          return false;
        }
        out.maxNumber = it->get<double>();
      }
      if (const auto it = obj.find("one_of"); it != obj.end()) {
        if (!it->is_array()) {
          error = std::format("Field '{}' 'one_of' must be an array", out.name);
          return false;
        }
        for (const auto& v : *it) {
          if (!v.is_number_integer()) {
            error = std::format("Field '{}' 'one_of' must contain integers", out.name);
            return false;
          }
          out.intOneOf.push_back(v.get<std::int64_t>());
        }
      }
      if (const auto it = obj.find("values"); it != obj.end()) {
        if (!it->is_array()) {
          error = std::format("Field '{}' 'values' must be an array", out.name);
          return false;
        }
        for (const auto& v : *it) {
          if (!v.is_string()) {
            error = std::format("Field '{}' 'values' must contain strings", out.name);
            return false;
          }
          out.enumValues.push_back(v.get<std::string>());
        }
      }
      if (out.kind == FieldKind::Enum && out.enumValues.empty()) {
        error = std::format("Enum field '{}' requires non-empty 'values'", out.name);
        return false;
      }
      if (const auto it = obj.find("non_empty_trimmed"); it != obj.end() && it->is_boolean())
        out.nonEmptyTrimmed = it->get<bool>();
      if (const auto it = obj.find("max_length"); it != obj.end() && it->is_number_unsigned())
        out.maxLength = it->get<std::size_t>();
      if (const auto it = obj.find("allow_empty"); it != obj.end() && it->is_boolean())
        out.allowEmptyPath = it->get<bool>();
      if (const auto it = obj.find("require_absolute"); it != obj.end() && it->is_boolean())
        out.requireAbsolutePath = it->get<bool>();

      if (const auto it = obj.find("allowed_counts"); it != obj.end() && it->is_array()) {
        for (const auto& v : *it)
          if (v.is_number_unsigned())
            out.allowedCounts.push_back(v.get<std::size_t>());
      }
      if (const auto it = obj.find("zero_allowed_indices"); it != obj.end() && it->is_array()) {
        for (const auto& v : *it)
          if (v.is_number_unsigned())
            out.zeroAllowedIndices.push_back(v.get<std::size_t>());
      }
      if (const auto it = obj.find("tokens"); it != obj.end() && it->is_array()) {
        for (const auto& v : *it)
          if (v.is_string())
            out.tokens.push_back(v.get<std::string>());
      }
      if (const auto it = obj.find("extended_tokens");
          it != obj.end() && it->is_array() && !it->empty()) {
        out.legacyTokenCount = out.tokens.size();
        for (const auto& v : *it)
          if (v.is_string())
            out.tokens.push_back(v.get<std::string>());
      }
      if (const auto it = obj.find("optional_prefix"); it != obj.end() && it->is_string())
        out.optionalPrefix = it->get<std::string>();
      if (const auto it = obj.find("required_visible"); it != obj.end() && it->is_array()) {
        for (const auto& v : *it)
          if (v.is_string())
            out.requiredVisible.push_back(v.get<std::string>());
      }
      if (const auto it = obj.find("required_hidden"); it != obj.end() && it->is_array()) {
        for (const auto& v : *it)
          if (v.is_string())
            out.requiredHidden.push_back(v.get<std::string>());
      }
      if (out.kind == FieldKind::CsvTogglePermutation && out.tokens.empty()) {
        error = std::format("csv_toggle_permutation field '{}' requires 'tokens'", out.name);
        return false;
      }

      if (out.kind == FieldKind::TableMap) {
        if (const auto it = obj.find("key_rule"); it != obj.end() && it->is_string()) {
          const auto rule = it->get<std::string_view>();
          if (rule == "non_empty")
            out.mapKeyRule = MapKeyRule::NonEmpty;
          else if (rule == "palette_role")
            out.mapKeyRule = MapKeyRule::PaletteRole;
          else if (rule == "literal_or_normalized_absolute_path")
            out.mapKeyRule = MapKeyRule::LiteralOrNormalizedAbsolutePath;
          else {
            error = std::format("Field '{}' has unsupported key_rule '{}'", out.name, rule);
            return false;
          }
        }
        if (const auto it = obj.find("allowed_literals"); it != obj.end() && it->is_array()) {
          for (const auto& v : *it)
            if (v.is_string())
              out.allowedLiterals.push_back(v.get<std::string>());
        }
        if (const auto it = obj.find("value_type"); it != obj.end()) {
          auto nested = std::make_shared<FieldSpec>();
          if (!parseFieldSpec(*it, out.name + ".*", *nested, error))
            return false;
          out.valueType = std::move(nested);
        } else if (
            const auto refs = obj.find("field_refs"); refs != obj.end() && refs->is_array()
        ) {
          for (const auto& v : *refs)
            if (v.is_string())
              out.fieldRefs.push_back(v.get<std::string>());
        }
        if (const auto vfields = obj.find("value_fields");
            vfields != obj.end() && vfields->is_object()) {
          for (const auto& [k, v] : vfields->items()) {
            FieldSpec member;
            if (!parseFieldSpec(v, k, member, error))
              return false;
            out.valueFields.push_back(std::move(member));
          }
          if (const auto req = obj.find("required_keys"); req != obj.end() && req->is_array()) {
            for (const auto& v : *req)
              if (v.is_string())
                out.requiredKeys.push_back(v.get<std::string>());
          }
        }
        if (!out.valueType && out.fieldRefs.empty() && out.valueFields.empty()) {
          error = std::format(
              "table_map field '{}' requires value_type, field_refs, or value_fields",
              out.name
          );
          return false;
        }
      }

      return true;
    }

    fs::path currentExecutablePath() {
      std::error_code ec;
      auto exe = fs::read_symlink("/proc/self/exe", ec);
      return ec ? fs::path{} : exe;
    }

    std::vector<fs::path> splitColonPaths(std::string_view value) {
      std::vector<fs::path> out;
      std::size_t start = 0;
      while (start <= value.size()) {
        const auto end = value.find(':', start);
        const auto part = value.substr(start, end == std::string_view::npos ? end : end - start);
        if (!part.empty())
          out.emplace_back(part);
        if (end == std::string_view::npos)
          break;
        start = end + 1;
      }
      return out;
    }

    struct FileSignature {
      bool exists = false;
      std::uint64_t dev = 0;
      std::uint64_t ino = 0;
      std::uint64_t size = 0;
      std::int64_t mtimeSec = 0;
      std::int64_t mtimeNsec = 0;

      bool operator==(const FileSignature&) const = default;
    };

    FileSignature statFile(const fs::path& path) {
      struct stat st{};
      if (path.empty() || ::stat(path.c_str(), &st) != 0)
        return {};
      return {
          .exists = true,
          .dev = static_cast<std::uint64_t>(st.st_dev),
          .ino = static_cast<std::uint64_t>(st.st_ino),
          .size = static_cast<std::uint64_t>(st.st_size),
          .mtimeSec = static_cast<std::int64_t>(st.st_mtim.tv_sec),
          .mtimeNsec = static_cast<std::int64_t>(st.st_mtim.tv_nsec),
      };
    }

  } // namespace

  struct DeclarativeConfigSchema::Impl {
    std::vector<SectionSpec> sections;
    std::unordered_map<std::string, std::size_t> sectionIndex;
    toml::table defaults;
  };

  DeclarativeConfigSchema::LoadResult DeclarativeConfigSchema::loadFromFile(const fs::path& path) {
    LoadResult result;
    result.path = path;
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec) || ec) {
      result.status = SchemaLoadStatus::NotFound;
      result.error = path.empty() ? "Schema path is empty"
                                  : std::format("Schema file '{}' not found", path.string());
      return result;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
      result.status = SchemaLoadStatus::Malformed;
      result.error = std::format("Could not open schema file '{}'", path.string());
      return result;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return parseJson(buffer.str(), path);
  }

  DeclarativeConfigSchema::LoadResult
  DeclarativeConfigSchema::parseJson(std::string_view jsonText, const fs::path& originPath) {
    LoadResult result;
    result.path = originPath;
    nlohmann::json root;
    try {
      root = nlohmann::json::parse(jsonText);
    } catch (const std::exception& e) {
      result.status = SchemaLoadStatus::Malformed;
      result.error = std::format("Invalid JSON: {}", e.what());
      return result;
    }
    if (!root.is_object()) {
      result.status = SchemaLoadStatus::Malformed;
      result.error = "Schema root must be a JSON object";
      return result;
    }

    const auto versionIt = root.find("schema_version");
    if (versionIt == root.end() || !versionIt->is_number_integer()) {
      result.status = SchemaLoadStatus::Malformed;
      result.error = "Missing or non-integer 'schema_version'";
      return result;
    }
    result.foundVersion = versionIt->get<int>();
    if (result.foundVersion != kDeclarativeSchemaVersion) {
      result.status = SchemaLoadStatus::UnsupportedVersion;
      result.error = std::format(
          "Unsupported schema_version {} (expected {})",
          result.foundVersion,
          kDeclarativeSchemaVersion
      );
      return result;
    }

    const auto appIdIt = root.find("app_id");
    if (appIdIt == root.end()
        || !appIdIt->is_string()
        || appIdIt->get<std::string_view>().empty()) {
      result.status = SchemaLoadStatus::Malformed;
      result.error = "Missing or invalid 'app_id'";
      return result;
    }
    const auto sectionsIt = root.find("sections");
    if (sectionsIt == root.end() || !sectionsIt->is_object()) {
      result.status = SchemaLoadStatus::Malformed;
      result.error = "Missing or invalid 'sections' object";
      return result;
    }

    auto impl = std::make_shared<Impl>();
    for (const auto& [secName, secObj] : sectionsIt->items()) {
      if (!secObj.is_object()) {
        result.status = SchemaLoadStatus::Malformed;
        result.error = std::format("Section '{}' must be an object", secName);
        return result;
      }
      const auto fieldsIt = secObj.find("fields");
      if (fieldsIt == secObj.end() || !fieldsIt->is_object()) {
        result.status = SchemaLoadStatus::Malformed;
        result.error = std::format("Section '{}' must contain a 'fields' object", secName);
        return result;
      }
      SectionSpec section;
      section.name = secName;
      toml::table sectionDefaults;

      for (const auto& [fieldName, fieldObj] : fieldsIt->items()) {
        FieldSpec field;
        if (!parseFieldSpec(fieldObj, fieldName, field, result.error)) {
          result.status = SchemaLoadStatus::Malformed;
          return result;
        }
        if (const auto defIt = fieldObj.find("default"); defIt != fieldObj.end()) {
          if (!insertTomlDefault(sectionDefaults, fieldName, *defIt, result.error)) {
            result.status = SchemaLoadStatus::Malformed;
            return result;
          }
        }
        section.fieldIndex.emplace(field.name, section.fields.size());
        section.fields.push_back(std::move(field));
      }
      for (const auto& field : section.fields) {
        if (field.kind == FieldKind::TableMap && !field.fieldRefs.empty()) {
          for (const auto& ref : field.fieldRefs) {
            if (!section.fieldIndex.contains(ref)) {
              result.status = SchemaLoadStatus::Malformed;
              result.error =
                  std::format("table_map '{}' references unknown field '{}'", field.name, ref);
              return result;
            }
          }
        }
      }
      impl->defaults.insert_or_assign(secName, std::move(sectionDefaults));
      impl->sectionIndex.emplace(section.name, impl->sections.size());
      impl->sections.push_back(std::move(section));
    }

    DeclarativeConfigSchema schema;
    schema.m_impl = std::move(impl);
    schema.m_schemaVersion = result.foundVersion;
    schema.m_appId = appIdIt->get<std::string>();
    if (const auto it = root.find("display_name"); it != root.end() && it->is_string())
      schema.m_displayName = it->get<std::string>();
    else
      schema.m_displayName = schema.m_appId;
    if (const auto it = root.find("error_label"); it != root.end() && it->is_string())
      schema.m_errorLabel = it->get<std::string>();
    else
      schema.m_errorLabel = schema.m_displayName;

    result.status = SchemaLoadStatus::Ok;
    result.schema = std::move(schema);
    return result;
  }

  std::optional<ConfigurationProblem>
  DeclarativeConfigSchema::validate(const SourcedMergeResult& loaded) const {
    if (!loaded.config.firstError.empty())
      return ConfigurationProblem{loaded.config.firstErrorOrigin, loaded.config.firstError};
    if (!m_impl)
      return std::nullopt;

    const auto invalid = [&](const ConfigKeyPath& path, std::string message) {
      if (const auto* source = loaded.sources.winner(path))
        return ConfigurationProblem{source->origin, std::move(message)};
      return ConfigurationProblem{{}, std::move(message)};
    };

    for (const auto& [sectionKey, node] : loaded.config.merged) {
      const auto* table = node.as_table();
      const auto secIt = m_impl->sectionIndex.find(std::string(sectionKey.str()));
      if (table == nullptr || secIt == m_impl->sectionIndex.end()) {
        return invalid(
            {std::string(sectionKey.str())},
            std::format("Invalid {} section '{}'", m_errorLabel, sectionKey.str())
        );
      }
      const auto& section = m_impl->sections[secIt->second];
      for (const auto& [key, value] : *table) {
        const auto fieldIt = section.fieldIndex.find(std::string(key.str()));
        if (fieldIt == section.fieldIndex.end()) {
          return invalid(
              {section.name, std::string(key.str())},
              std::format("Invalid {} setting '{}.{}'", m_errorLabel, section.name, key.str())
          );
        }
        const auto& spec = section.fields[fieldIt->second];
        if (spec.kind == FieldKind::TableMap) {
          if (const auto badPath = validateTableMap(section, spec, value)) {
            std::string dotted;
            for (const auto& segment : *badPath)
              dotted = schema::joinPath(dotted, segment);
            return invalid(*badPath, std::format("Invalid {} setting '{}'", m_errorLabel, dotted));
          }
        } else if (!validScalarField(spec, value)) {
          return invalid(
              {section.name, spec.name},
              std::format("Invalid {} setting '{}.{}'", m_errorLabel, section.name, spec.name)
          );
        }
      }
    }
    return std::nullopt;
  }

  const toml::node* DeclarativeConfigSchema::defaultValue(const ConfigKeyPath& path) const {
    if (!m_impl)
      return nullptr;
    return findTomlPath(m_impl->defaults, path);
  }

  std::vector<ConfigKeyPath>
  DeclarativeConfigSchema::keysForCategory(std::string_view category, bool resettableOnly) const {
    std::vector<ConfigKeyPath> out;
    if (!m_impl)
      return out;
    for (const auto& section : m_impl->sections) {
      for (const auto& field : section.fields) {
        if (field.category == category && (!resettableOnly || field.resettable))
          out.push_back({section.name, field.name});
      }
    }
    return out;
  }

  std::vector<ConfigKeyPath> DeclarativeConfigSchema::allResettableKeys() const {
    std::vector<ConfigKeyPath> out;
    if (!m_impl)
      return out;
    for (const auto& section : m_impl->sections) {
      for (const auto& field : section.fields) {
        if (field.resettable && !field.category.empty())
          out.push_back({section.name, field.name});
      }
    }
    return out;
  }

  static fs::path discoverAppConfigSchemaPath(
      std::string_view appId,
      const SchemaDiscoveryContext& context,
      const fs::path& userDataDir
  ) {
    if (appId.empty())
      return {};
    const std::string filename = std::format("{}.json", appId);
    std::vector<fs::path> candidates;
    if (!context.envOverrideDir.empty())
      candidates.push_back(fs::path(context.envOverrideDir) / filename);
    if (!context.executablePath.empty()) {
      const auto exeDir = context.executablePath.parent_path();
      candidates.push_back(exeDir / "config-schemas" / filename);
      candidates.push_back(exeDir / ".." / "share" / "nythera" / "config-schemas" / filename);
    }
    if (!userDataDir.empty())
      candidates.push_back(userDataDir / "config-schemas" / filename);
    for (const auto& dir : context.xdgDataDirs) {
      if (!dir.empty())
        candidates.push_back(dir / "nythera" / "config-schemas" / filename);
    }
    if (!context.installPrefix.empty() || !context.installDatadir.empty()) {
      const auto datadir =
          context.installDatadir.empty() ? fs::path("share") : context.installDatadir;
      if (datadir.is_absolute()) {
        candidates.push_back(datadir / "nythera" / "config-schemas" / filename);
      } else if (!context.installPrefix.empty()) {
        candidates.push_back(
            context.installPrefix / datadir / "nythera" / "config-schemas" / filename
        );
      }
    }
    candidates.push_back(fs::path("/usr/local/share/nythera/config-schemas") / filename);
    candidates.push_back(fs::path("/usr/share/nythera/config-schemas") / filename);

    std::error_code ec;
    for (const auto& candidate : candidates) {
      if (!candidate.empty() && fs::is_regular_file(candidate, ec) && !ec)
        return candidate;
    }
    return {};
  }

  fs::path
  discoverAppConfigSchemaPath(std::string_view appId, const SchemaDiscoveryContext& context) {
    return discoverAppConfigSchemaPath(appId, context, {});
  }

  fs::path discoverAppConfigSchemaPath(std::string_view appId) {
    SchemaDiscoveryContext ctx;
    if (const char* envDir = std::getenv("NYTHERA_CONFIG_SCHEMAS_DIR"); envDir && envDir[0] != '\0')
      ctx.envOverrideDir = envDir;
    ctx.executablePath = currentExecutablePath();
    if (const char* xdgDirs = std::getenv("XDG_DATA_DIRS"); xdgDirs && xdgDirs[0] != '\0') {
      for (auto& dir : splitColonPaths(xdgDirs))
        ctx.xdgDataDirs.push_back(std::move(dir));
    }
    ctx.installPrefix = paths::installPrefix();
    ctx.installDatadir = paths::installDatadir();
    return discoverAppConfigSchemaPath(appId, ctx, FileUtils::sharedDataDir());
  }

  bool isExecutableInstalled(
      std::string_view executableName,
      std::string_view pathEnv,
      const std::vector<fs::path>& extraDirs
  ) {
    if (executableName.empty())
      return false;
    std::vector<fs::path> dirs = extraDirs;
    if (!pathEnv.empty()) {
      for (auto& dir : splitColonPaths(pathEnv))
        dirs.push_back(std::move(dir));
    } else if (const char* envPath = std::getenv("PATH"); envPath && envPath[0] != '\0') {
      for (auto& dir : splitColonPaths(envPath))
        dirs.push_back(std::move(dir));
    }
    const auto exe = currentExecutablePath();
    if (!exe.empty())
      dirs.push_back(exe.parent_path());
    dirs.emplace_back("/usr/local/bin");
    dirs.emplace_back("/usr/bin");

    std::error_code ec;
    for (const auto& dir : dirs) {
      if (dir.empty())
        continue;
      const auto candidate = dir / executableName;
      if (fs::is_regular_file(candidate, ec) && !ec && ::access(candidate.c_str(), X_OK) == 0)
        return true;
    }
    return false;
  }

  ApplicationConfigMonitor::Validator
  makeDeclarativeAppConfigValidator(DeclarativeValidatorOptions options) {
    struct State {
      DeclarativeValidatorOptions options;
      fs::path cachedPath;
      FileSignature cachedSig;
      SchemaLoadResult cachedResult;
    };
    auto state = std::make_shared<State>(State{.options = std::move(options)});

    return [state](const SourcedMergeResult& loaded) -> std::optional<ConfigurationProblem> {
      if (!loaded.config.firstError.empty())
        return ConfigurationProblem{loaded.config.firstErrorOrigin, loaded.config.firstError};

      const fs::path schemaPath = state->options.resolveSchemaPath
          ? state->options.resolveSchemaPath()
          : discoverAppConfigSchemaPath(state->options.appId);
      if (schemaPath.empty()) {
        state->cachedPath.clear();
        state->cachedSig = {};
        state->cachedResult = {};
        const bool installed = state->options.requireSchema
            || (state->options.isApplicationInstalled && state->options.isApplicationInstalled());
        if (installed) {
          return ConfigurationProblem{
              {},
              std::format("Configuration schema for {} is missing", state->options.displayName)
          };
        }
        return std::nullopt;
      }

      const FileSignature sig = statFile(schemaPath);
      if (!sig.exists) {
        return ConfigurationProblem{
            {.file = schemaPath},
            std::format("Configuration schema for {} is missing", state->options.displayName),
        };
      }
      if (schemaPath != state->cachedPath || sig != state->cachedSig) {
        state->cachedPath = schemaPath;
        state->cachedSig = sig;
        state->cachedResult = DeclarativeConfigSchema::loadFromFile(schemaPath);
      }
      if (!state->cachedResult.ok()) {
        return ConfigurationProblem{
            {.file = schemaPath},
            std::format(
                "Invalid configuration schema for {}: {}",
                state->options.displayName,
                state->cachedResult.error
            ),
        };
      }

      auto problem = state->cachedResult.schema->validate(loaded);
      if (problem
          && state->options.trustAttestedWrites
          && matchesValidatedApplicationConfigWrite(
              state->options.appId,
              state->options.configDir,
              loaded
          )) {
        problem.reset();
      }
      return problem;
    };
  }

} // namespace nythera::config
