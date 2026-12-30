#ifndef slic3r_GUI_PlatePrintContext_hpp_
#define slic3r_GUI_PlatePrintContext_hpp_

#include <wx/wxprec.h>

#include "DeviceManager.hpp"
#include "DeviceCore/DevConfigUtil.h"
#include "PartPlate.hpp"
#include "Plater.hpp"
#include "libslic3r/Config.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "slic3r/Utils/NetworkAgentFactory.hpp"

#include "MPWBeltConnectionBounds.hpp"

#include <utility>
#include <string>
#include <vector>

namespace Slic3r::GUI {

inline PartPlate* selected_print_plate(Plater* plater)
{
    return plater ? plater->get_partplate_list().get_selected_plate() : nullptr;
}

// Explicit custom alternatives are safe to offer only for the same model,
// local host/port and build volume. Never replace a connected custom machine
// with a stock profile just because its nozzle diameter matches.
inline bool custom_nozzle_variant_peer(const Preset& current, const Preset& candidate)
{
    if (current.is_system || candidate.is_system || candidate.is_external ||
        candidate.is_default || candidate.printer_technology() != ptFFF)
        return false;
    const auto string_value = [](const DynamicPrintConfig& cfg, const char* key) {
        const auto* option = cfg.option<ConfigOptionString>(key);
        return option ? option->value : std::string{};
    };
    const auto model = string_value(current.config, "printer_model");
    if (model.empty() || model != string_value(candidate.config, "printer_model") ||
        string_value(current.config, "print_host") != string_value(candidate.config, "print_host") ||
        string_value(current.config, "printhost_port") != string_value(candidate.config, "printhost_port"))
        return false;
    for (const char* key : {"printable_area", "printable_height"}) {
        const auto* a = current.config.option(key);
        const auto* b = candidate.config.option(key);
        if (!a || !b || !(*a == *b)) return false;
    }
    return true;
}

// Preserve the project printer when a workspace starts using plate printers.
// Prepare all copies before changing any plate so allocation errors cannot
// leave half of a row following a different printer.
inline bool capture_inherited_plate_profiles(const std::vector<PartPlate*>& plates,
                                             PlatePrinterProfile project_profile)
{
    if (!project_profile.valid())
        return false;
    project_profile.remove_local_settings();

    std::vector<std::pair<PartPlate*, PlatePrinterProfile>> captures;
    for (PartPlate* plate : plates)
        if (plate && !plate->printer_profile().assigned())
            captures.emplace_back(plate, project_profile);
    for (auto& [plate, profile] : captures)
        plate->set_printer_profile(std::move(profile), false);
    return true;
}

inline std::string plate_printer_model_id(const DynamicPrintConfig& config, const PresetBundle& bundle)
{
    const auto* model = config.option<ConfigOptionString>("printer_model");
    if (model != nullptr)
        for (const auto& [name, vendor] : bundle.vendors)
            for (const auto& printer : vendor.models)
                if (printer.name == model->value)
                    return printer.model_id;
    return {};
}

enum class PlateDeviceCompatibility { Unknown, Compatible, Incompatible };

inline PlateDeviceCompatibility plate_device_compatibility(const PlatePrinterProfile& profile,
                                                            const PresetBundle& bundle, MachineObject& machine)
{
    const auto model = plate_printer_model_id(profile.config, bundle);
    if (model.empty() || machine.printer_type.empty())
        return PlateDeviceCompatibility::Unknown;
    return DevPrinterConfigUtil::is_printer_model_compatible(model, machine) ?
        PlateDeviceCompatibility::Compatible : PlateDeviceCompatibility::Incompatible;
}

// An unbound mixed-workspace plate may auto-select only an unambiguous,
// known-compatible Bambu device. Unknown or multiple compatible machines
// require explicit user selection; list ordering is not printer identity.
inline MachineObject* unique_compatible_plate_device(const std::string& model_id,
                                                     const std::vector<MachineObject*>& machines)
{
    if (model_id.empty())
        return nullptr;
    MachineObject* match = nullptr;
    for (auto* machine : machines) {
        if (!machine || machine->printer_type.empty() ||
            !DevPrinterConfigUtil::is_printer_model_compatible(model_id, *machine))
            continue;
        if (match && match != machine)
            return nullptr;
        match = machine;
    }
    return match;
}

inline DynamicPrintConfig* plate_print_host_config(const PlatePrinterProfile* profile, PresetBundle& bundle)
{
    auto& edited = bundle.printers.get_edited_preset();
    if (profile == nullptr || !profile->assigned())
        return &edited.config;

    // Project files carry slicing settings. Use the matching installed preset for the connection.
    const auto* name = profile->config.option<ConfigOptionString>("printer_settings_id");
    if (name == nullptr || name->value.empty())
        return nullptr;
    // The default lookup returns the edited copy for the selected preset.
    // Fetch the installed preset explicitly so hardware-safe fallback is independent.
    Preset* local = bundle.printers.find_preset(name->value, false, true);
    if (local == nullptr || local->name != name->value || local->is_external || local->is_project_embedded)
        return nullptr;

    const auto matches_plate = [&](const DynamicPrintConfig& candidate) {
        for (const char* key : {"printer_model", "printer_variant", "gcode_flavor", "nozzle_diameter",
                                "printable_area", "printable_height", "belt_printer", "belt_printer_infinite_y",
                                "belt_slice_rotation", "belt_slice_rotation_angle"}) {
            const ConfigOption* saved = profile->config.option(key);
            const ConfigOption* option = candidate.option(key);
            if ((saved == nullptr) != (option == nullptr) ||
                (saved && (saved->type() != option->type() || !(*saved == *option)))) {
                // A longer belt with the same origin and width still contains
                // every position in the captured plate. Keep its slicing config;
                // only resolve the connection from the matching local preset.
                const auto* belt = profile->config.option<ConfigOptionBool>("belt_printer");
                const auto* current_belt = candidate.option<ConfigOptionBool>("belt_printer");
                const auto* old_area = dynamic_cast<const ConfigOptionPoints*>(saved);
                const auto* new_area = dynamic_cast<const ConfigOptionPoints*>(option);
                if (std::string(key) == "printable_area" && belt && belt->value &&
                    current_belt && current_belt->value && old_area && new_area &&
                    mpw_belt_length_expansion(old_area->values, new_area->values))
                    continue;
                return false;
            }
        }
        return true;
    };

    // A selected preset can have unsaved connection edits, but it may also
    // have unsaved changes to the hardware. Resolve the connection only from a
    // configuration that still matches the plate's captured hardware.
    if (bundle.printers.get_selected_preset().name == local->name && matches_plate(edited.config))
        return &edited.config;
    return matches_plate(local->config) ? &local->config : nullptr;
}

inline DynamicPrintConfig* plate_print_host_config(const PartPlate* plate, PresetBundle& bundle)
{
    return plate_print_host_config(plate ? &plate->printer_profile() : nullptr, bundle);
}

inline PrinterConnectionMode plate_connection_mode(const PlatePrinterProfile* profile, PresetBundle& bundle)
{
    const auto& config = profile && profile->assigned() ? profile->config : bundle.printers.get_edited_preset().config;
    const auto* mode = config.option<ConfigOptionEnum<PrinterConnectionMode>>("printer_connection_mode");
    return mode ? mode->value : PrinterConnectionMode::Inherit;
}

inline std::string plate_printer_agent_id(const PlatePrinterProfile* profile, PresetBundle& bundle)
{
    const auto* config = plate_print_host_config(profile, bundle);
    if (config == nullptr)
        return {};

    const auto* agent = config->option<ConfigOptionString>("printer_agent");
    const auto* third_party_host = config->option<ConfigOptionBool>("bbl_use_printhost");
    const bool is_bambu = bundle.get_vendor_type(*config) == VendorType::Marlin_BBL;
    const auto mode = plate_connection_mode(profile, bundle);
    if (mode == PrinterConnectionMode::PrintHost)
        return ORCA_PRINTER_AGENT_ID;
    if (mode == PrinterConnectionMode::PrinterAgent && is_bambu)
        return agent && !agent->value.empty() ? agent->value : BBL_PRINTER_AGENT_ID;
    const bool use_third_party_host = profile && profile->assigned() && is_bambu && third_party_host && third_party_host->value;
    if (agent && !agent->value.empty() && !(use_third_party_host && agent->value == BBL_PRINTER_AGENT_ID))
        return agent->value;
    return is_bambu && !use_third_party_host ? BBL_PRINTER_AGENT_ID : ORCA_PRINTER_AGENT_ID;
}

inline std::string plate_printer_agent_id(const PartPlate* plate, PresetBundle& bundle)
{
    return plate_printer_agent_id(plate ? &plate->printer_profile() : nullptr, bundle);
}

enum class DeviceTabRoute { PrintHost, Bambu, PrinterAgent };

inline DeviceTabRoute plate_device_tab_route(const PlatePrinterProfile* profile, PresetBundle& bundle, bool application_agents)
{
    const auto mode = plate_connection_mode(profile, bundle);
    const bool assigned = profile && profile->assigned();
    if (assigned || mode != PrinterConnectionMode::Inherit) {
        const auto id = plate_printer_agent_id(profile, bundle);
        if (id == BBL_PRINTER_AGENT_ID)
            return DeviceTabRoute::Bambu;
        if (id.empty() || (id == ORCA_PRINTER_AGENT_ID && (assigned || mode == PrinterConnectionMode::PrintHost)))
            return DeviceTabRoute::PrintHost;
        return DeviceTabRoute::PrinterAgent;
    }
    if (application_agents) {
        const auto id = plate_printer_agent_id(profile, bundle);
        if (id != ORCA_PRINTER_AGENT_ID && id != BBL_PRINTER_AGENT_ID && !id.empty())
            return DeviceTabRoute::PrinterAgent;
    }
    if (bundle.use_bbl_device_tab())
        return DeviceTabRoute::Bambu;
    return application_agents ? DeviceTabRoute::PrinterAgent : DeviceTabRoute::PrintHost;
}

inline std::string plate_print_host_device_id(const DynamicPrintConfig& config)
{
    const auto& host = config.opt_string("print_host");
    return host.empty() ? std::string{} : MachineObject::dev_id_from_address(host, config.opt_string("printhost_port"));
}

// A Moonraker agent can manage unrelated printers. Only the local preset's
// address identifies which one belongs to this plate, even in a single-printer project.
inline std::string moonraker_target(const PartPlate* plate, PresetBundle& bundle)
{
    if (plate_printer_agent_id(plate, bundle) != MOONRAKER_PRINTER_AGENT_ID)
        return {};
    const auto* config = plate_print_host_config(plate, bundle);
    return config ? plate_print_host_device_id(*config) : std::string{};
}

} // namespace Slic3r::GUI

#endif
