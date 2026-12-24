#pragma once

#include <algorithm>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

namespace Slic3r::MPW {

// This opt-in table is a supplementary restriction, not a replacement for
// Orca's existing vendor, inherited-printer, and expression compatibility.
// It never changes a filament preset or a project's saved configuration.
using FilamentPrinterScope = std::map<std::string, std::vector<std::string>>;

inline FilamentPrinterScope parse_filament_printer_scope(const nlohmann::json& config)
{
    if (!config.is_object() || config.at("schema") != 1 || !config.at("filaments").is_object())
        throw std::invalid_argument("expected compatibility scope schema 1 and a filaments object");

    FilamentPrinterScope result;
    for (auto entry = config.at("filaments").begin(); entry != config.at("filaments").end(); ++entry) {
        if (entry.key().empty() || !entry.value().is_array() || entry.value().empty())
            throw std::invalid_argument("expected a nonempty exact filament name and printer family list");
        std::vector<std::string> allowed;
        for (const auto& printer : entry.value()) {
            if (!printer.is_string() || printer.get_ref<const std::string&>().empty())
                throw std::invalid_argument("expected a nonempty exact printer preset name");
            allowed.push_back(printer.get<std::string>());
        }
        result.emplace(entry.key(), std::move(allowed));
    }
    return result;
}

inline bool filament_printer_scope_allows(const FilamentPrinterScope& scope, const std::string& filament_name,
                                           const std::string& printer_name, const std::string& printer_parent)
{
    const auto found = scope.find(filament_name);
    // Retain the native behavior when a printer context has not loaded yet.
    // Once a printer is known, only explicit names and its immediate parent
    // are allowed (the same inheritance rule used by Orca's standard fields).
    if (found == scope.end() || printer_name.empty())
        return true;
    const auto& allowed = found->second;
    return std::find(allowed.begin(), allowed.end(), printer_name) != allowed.end() ||
           (!printer_parent.empty() && std::find(allowed.begin(), allowed.end(), printer_parent) != allowed.end());
}

} // namespace Slic3r::MPW
