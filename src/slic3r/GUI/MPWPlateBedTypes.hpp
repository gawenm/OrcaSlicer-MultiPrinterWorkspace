#ifndef slic3r_MPWPlateBedTypes_hpp_
#define slic3r_MPWPlateBedTypes_hpp_

#include "PartPlate.hpp"
#include "libslic3r/PresetBundle.hpp"
#include <algorithm>
#include <string>
#include <vector>

namespace Slic3r::GUI {

// The assigned profile is the printer for this plate, regardless of the project
// bundle's selected printer. Use the same model exclusion metadata as the
// sidebar and Plate Settings dialog, not the currently displayed combo box.
inline std::vector<BedType> supported_plate_bed_types(const PartPlate& plate, PresetBundle& bundle,
                                                      const VendorProfile::PrinterModel* project_model)
{
    const auto& profile = plate.printer_profile();
    const bool assigned = profile.assigned();
    const auto& printer = assigned ? profile.config : bundle.printers.get_edited_preset().config;
    const auto* multi = printer.option<ConfigOptionBool>("support_multi_bed_types");
    if (!(assigned ? profile.is_bambu : bundle.is_bbl_vendor()) && !belt_bed_enabled(printer) && !(multi && multi->value))
        return {};

    const VendorProfile::PrinterModel* model = assigned ? nullptr : project_model;
    if (assigned)
        if (const auto* model_name = printer.option<ConfigOptionString>("printer_model")) {
            for (const auto& vendor : bundle.vendors) {
                const auto& models = vendor.second.models;
                const auto found = std::find_if(models.begin(), models.end(), [&](const auto& candidate) {
                    return candidate.name == model_name->value;
                });
                if (found != models.end()) {
                    model = &*found;
                    break;
                }
            }
        }
    std::vector<BedType> out;
    const auto& labels = print_config_def.get("curr_bed_type")->enum_labels;
    for (size_t i = 0; i < labels.size(); ++i) {
        if (BedType(i + 1) == btBelt && !belt_bed_enabled(printer))
        continue;
    if (model && std::find(model->not_support_bed_types.begin(), model->not_support_bed_types.end(), labels[i])
                         != model->not_support_bed_types.end())
            continue;
        out.emplace_back(BedType(i + 1));
    }
    return out;
}

}
#endif
