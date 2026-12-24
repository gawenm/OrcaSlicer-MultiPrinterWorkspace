#pragma once
namespace Slic3r {
class DynamicPrintConfig;
struct Calib_Params;
double vfa_belt_speed_limit(const DynamicPrintConfig& printer);
bool vfa_belt_speed_exceeded(const Calib_Params& params, const DynamicPrintConfig& printer);
}
