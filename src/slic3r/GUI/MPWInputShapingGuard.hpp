#pragma once
#include "libslic3r/PrintConfig.hpp"
#include "I18N.hpp"

namespace Slic3r::GUI {

// Mirror GCodeWriter::set_input_shaping's supported firmware implementations.
// Bambu's stock motion calibration is managed by the machine, not these generic
// G-code sweep commands. Never advise changing the profile's firmware to fake
// support. Return an empty string only when an implementation is available.
inline wxString mpw_input_shaping_unavailable(const DynamicPrintConfig& printer)
{
    const auto* model = printer.option<ConfigOptionString>("printer_model");
    if (model && model->value.rfind("Bambu Lab ", 0) == 0)
        return _L("Generic input-shaping sweeps are not supported by this Bambu Lab printer. "
                  "Use the printer's built-in machine calibration / vibration compensation "
                  "from its Calibration menu or Bambu Studio's Device settings. "
                  "Do not change the G-code flavor to force a sweep.");
    const auto* flavor = printer.option<ConfigOptionEnum<GCodeFlavor>>("gcode_flavor");
    if (flavor && (flavor->value == gcfKlipper || flavor->value == gcfRepRapFirmware || flavor->value == gcfMarlinFirmware))
        return {};
    return _L("Generic input-shaping sweeps require Klipper, RepRapFirmware or Marlin 2.1.2 "
              "or newer with input shaping enabled. Use the printer's native vibration "
              "calibration if available. Only change the G-code flavor if it matches the "
              "firmware actually installed.");
}

} // namespace Slic3r::GUI
