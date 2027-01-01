#pragma once

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace Slic3r {

// Candidates must already be filtered to the same machine and connection
// route. Prefer the matching named revision (or a generated sibling), but
// never pick arbitrarily between genuinely different saved presets.
inline std::string preferred_nozzle_variant_peer(const std::string& current_name,
                                                 const std::string& current_variant,
                                                 const std::string& target_variant,
                                                 const std::vector<std::string>& candidates)
{
    if (candidates.size() == 1)
        return candidates.front();
    if (current_variant.empty() || target_variant.empty())
        return {};
    std::set<std::string> exact;
    const auto consider = [&](const std::string& name) {
        if (std::find(candidates.begin(), candidates.end(), name) != candidates.end())
            exact.insert(name);
    };
    const std::string old_suffix = " [" + current_variant + " mm]";
    const std::string new_suffix = " [" + target_variant + " mm]";
    if (current_name.size() > old_suffix.size() &&
        current_name.compare(current_name.size() - old_suffix.size(), old_suffix.size(), old_suffix) == 0) {
        const std::string stem = current_name.substr(0, current_name.size() - old_suffix.size());
        consider(stem);
        consider(stem + new_suffix);
    } else {
        consider(current_name + new_suffix);
        const auto numeric = [](char c) { return (c >= '0' && c <= '9') || c == '.'; };
        for (auto pos = current_name.find(current_variant); pos != std::string::npos;
             pos = current_name.find(current_variant, pos + current_variant.size())) {
            const auto end = pos + current_variant.size();
            if ((pos && numeric(current_name[pos - 1])) || (end < current_name.size() && numeric(current_name[end])))
                continue;
            std::string peer = current_name;
            peer.replace(pos, current_variant.size(), target_variant);
            consider(peer);
        }
    }
    return exact.size() == 1 ? *exact.begin() : std::string{};
}

} // namespace Slic3r
