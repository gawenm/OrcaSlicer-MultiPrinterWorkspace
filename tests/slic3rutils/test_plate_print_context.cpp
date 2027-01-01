#include <catch2/catch_test_macros.hpp>

#include "libslic3r/Config.hpp"
#include "libslic3r/NozzleVariantChoice.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "slic3r/GUI/PartPlate.hpp"
#include "slic3r/GUI/DeviceManager.hpp"
#include "slic3r/GUI/PlatePrintContext.hpp"
#include "slic3r/Utils/NetworkAgentFactory.hpp"

using namespace Slic3r;
using namespace Slic3r::GUI;

TEST_CASE("Inherited plates retain their project printer when a mixed workspace is created", "[PlatePrinterProfile]")
{
    DynamicPrintConfig config;
    config.apply(FullPrintConfig::defaults());
    config.opt_string("printer_settings_id", true) = "Project P1S";
    config.opt_string("printer_model", true) = "Bambu Lab P1S";
    config.opt_string("printhost_apikey", true) = "local-secret";
    config.opt_string("machine_start_gcode", true) = "P1S_START";
    config.set_key_value("printer_technology", new ConfigOptionEnum<PrinterTechnology>(ptFFF));
    config.set_key_value("printable_height", new ConfigOptionFloat(250.));
    config.set_key_value("printable_area", new ConfigOptionPoints({{0, 0}, {256, 0}, {256, 256}, {0, 256}}));
    config.set_key_value("nozzle_diameter", new ConfigOptionFloats({0.4}));
    config.set_key_value("filament_type", new ConfigOptionStrings({"ABS"}));
    PlatePrinterProfile project{config, true};
    REQUIRE(project.valid());

    PartPlate first;
    PartPlate second;
    PartPlate belt;
    first.set_index(0);
    second.set_index(1);
    belt.set_index(2);
    auto belt_config = config;
    belt_config.opt_string("printer_settings_id", true) = "CR-30";
    belt.set_printer_profile({belt_config, false});

    REQUIRE(capture_inherited_plate_profiles({&first, &second, &belt}, project));
    project.config.opt_string("printer_settings_id", true) = "Changed project printer";
    CHECK(first.printer_profile().config.opt_string("printer_settings_id") == "Project P1S");
    CHECK(second.printer_profile().config.opt_string("printer_settings_id") == "Project P1S");
    CHECK(belt.printer_profile().config.opt_string("printer_settings_id") == "CR-30");
    CHECK(first.printer_profile().is_bambu);
    CHECK_FALSE(first.printer_profile().config.has("printhost_apikey"));
    PresetBundle bundle;
    CHECK(first.build_print_config(bundle).opt_string("printer_model") == "Bambu Lab P1S");
    CHECK(first.build_print_config(bundle).opt_string("machine_start_gcode") == "P1S_START");

    PartPlate uncaptured;
    uncaptured.set_index(3);
    CHECK_FALSE(capture_inherited_plate_profiles({&uncaptured}, {}));
    CHECK_FALSE(uncaptured.printer_profile().assigned());
}

TEST_CASE("Assigned plates use the installed printer preset for networking", "[printer_agent][plate]")
{
    PresetBundle bundle;
    auto& bambu_model = bundle.vendors["BBL"].models.emplace_back();
    bambu_model.name = "Test Bambu";
    bambu_model.model_id = "C11";

    const auto install = [&](const std::string& name, const std::string& model, const std::string& host) {
        auto config = bundle.printers.default_preset().config;
        config.opt_string("printer_model", true) = model;
        config.opt_string("printer_settings_id", true) = name;
        config.opt_string("print_host", true) = host;
        bundle.printers.load_preset("", name, std::move(config), false);
        const auto* preset = bundle.printers.find_preset(name, false);
        REQUIRE(preset != nullptr);
        PlatePrinterProfile profile{preset->config, model == "Test Bambu"};
        profile.remove_local_settings();
        return profile;
    };

    auto bambu = install("Test P1S", "Test Bambu", "");
    auto belt = install("Test Belt", "Test Klipper", "https://belt.example.test");
    auto ender = install("Test Ender", "Test Klipper", "ender.example.test");
    bundle.printers.select_preset_by_name("Test P1S", true);

    auto* belt_config = plate_print_host_config(&belt, bundle);
    REQUIRE(belt_config != nullptr);
    CHECK(plate_print_host_device_id(*belt_config) == "belt.example.test");
    CHECK(plate_printer_agent_id(&bambu, bundle) == BBL_PRINTER_AGENT_ID);
    CHECK(plate_printer_agent_id(&belt, bundle) == ORCA_PRINTER_AGENT_ID);

    belt_config->opt_string("printer_agent", true) = MOONRAKER_PRINTER_AGENT_ID;
    belt_config->opt_string("printhost_port", true) = "7125";
    CHECK(plate_printer_agent_id(&belt, bundle) == MOONRAKER_PRINTER_AGENT_ID);
    CHECK(plate_print_host_device_id(*belt_config) == "belt.example.test:7125");

    auto* ender_config = plate_print_host_config(&ender, bundle);
    REQUIRE(ender_config != nullptr);
    ender_config->opt_string("printer_agent", true) = MOONRAKER_PRINTER_AGENT_ID;
    CHECK(plate_printer_agent_id(&ender, bundle) == MOONRAKER_PRINTER_AGENT_ID);
    CHECK(plate_print_host_device_id(*ender_config) == "ender.example.test");

    belt.config.set_deserialize_strict("printer_connection_mode", "print_host");
    CHECK(plate_printer_agent_id(&belt, bundle) == ORCA_PRINTER_AGENT_ID);
    CHECK(plate_printer_agent_id(&ender, bundle) == MOONRAKER_PRINTER_AGENT_ID);
    belt.config.set_deserialize_strict("printer_connection_mode", "printer_agent");
    CHECK(plate_printer_agent_id(&belt, bundle) == MOONRAKER_PRINTER_AGENT_ID);

    bundle.printers.select_preset_by_name("Test Ender", true);
    auto& edited = bundle.printers.get_edited_preset().config;
    edited.opt_string("print_host", true) = "new-ender.example.test";
    CHECK(plate_printer_agent_id(&bambu, bundle) == BBL_PRINTER_AGENT_ID);
    CHECK(plate_printer_model_id(bambu.config, bundle) == "C11");
    MachineObject selected(nullptr, nullptr, "Test", "test-device", "192.0.2.1");
    selected.printer_type = "C11";
    CHECK(plate_device_compatibility(bambu, bundle, selected) == PlateDeviceCompatibility::Compatible);
    selected.printer_type = "test-belt-model";
    CHECK(plate_device_compatibility(bambu, bundle, selected) == PlateDeviceCompatibility::Incompatible);
    selected.printer_type.clear();
    CHECK(plate_device_compatibility(bambu, bundle, selected) == PlateDeviceCompatibility::Unknown);
    CHECK(plate_print_host_device_id(*plate_print_host_config(&ender, bundle)) == "new-ender.example.test");
    CHECK(plate_print_host_device_id(*plate_print_host_config(&belt, bundle)) == "belt.example.test:7125");

    edited.opt_string("printer_model", true) = "Test Bambu";
    REQUIRE(plate_print_host_config(&ender, bundle) != nullptr);
    CHECK(plate_print_host_device_id(*plate_print_host_config(&ender, bundle)) == "ender.example.test");
    CHECK(plate_printer_agent_id(&ender, bundle) == MOONRAKER_PRINTER_AGENT_ID);
    CHECK(plate_print_host_device_id(*plate_print_host_config(&belt, bundle)) == "belt.example.test:7125");
    edited.opt_string("printer_model", true) = "Test Klipper";
    CHECK(plate_print_host_device_id(*plate_print_host_config(&ender, bundle)) == "new-ender.example.test");

    auto* bambu_host_config = plate_print_host_config(&bambu, bundle);
    REQUIRE(bambu_host_config != nullptr);
    bambu_host_config->set_key_value("bbl_use_printhost", new ConfigOptionBool(true));
    CHECK(plate_printer_agent_id(&bambu, bundle) == ORCA_PRINTER_AGENT_ID);

    bambu_host_config->opt_string("printer_agent", true) = "test-bkbuddy";
    bambu.config.set_deserialize_strict("printer_connection_mode", "printer_agent");
    CHECK(plate_printer_agent_id(&bambu, bundle) == "test-bkbuddy");
    CHECK(plate_device_tab_route(&bambu, bundle, false) == DeviceTabRoute::PrinterAgent);
    bambu.config.set_deserialize_strict("printer_connection_mode", "print_host");
    CHECK(plate_printer_agent_id(&bambu, bundle) == ORCA_PRINTER_AGENT_ID);

    CHECK(plate_device_tab_route(&bambu, bundle, true) == DeviceTabRoute::PrintHost);
    bambu.config.set_deserialize_strict("printer_connection_mode", "inherit");
    CHECK(plate_device_tab_route(&bambu, bundle, false) == DeviceTabRoute::PrinterAgent);
    CHECK(plate_device_tab_route(&belt, bundle, false) == DeviceTabRoute::PrinterAgent);

    edited.set_deserialize_strict("printer_connection_mode", "print_host");
    CHECK(plate_device_tab_route(nullptr, bundle, true) == DeviceTabRoute::PrintHost);
    edited.set_deserialize_strict("printer_connection_mode", "printer_agent");
    CHECK(plate_device_tab_route(nullptr, bundle, false) == DeviceTabRoute::PrinterAgent);

    ender.config.opt_string("printer_variant", true) = "mismatched variant";
    CHECK(plate_print_host_config(&ender, bundle) == nullptr);
    CHECK(plate_printer_agent_id(&ender, bundle).empty());
    belt.config.opt_string("printer_settings_id", true) = "Unknown preset";
    CHECK(plate_print_host_config(&belt, bundle) == nullptr);
}

TEST_CASE("Assigned plate connection fails closed when installed hardware changes", "[printer_agent][plate]")
{
    PresetBundle bundle;
    auto config = bundle.printers.default_preset().config;
    config.opt_string("printer_settings_id", true) = "MPW hardware test";
    config.opt_string("printer_model", true) = "Test Klipper";
    config.opt_string("print_host", true) = "original.example.test";
    config.opt_string("printer_agent", true) = MOONRAKER_PRINTER_AGENT_ID;
    config.set_key_value("nozzle_diameter", new ConfigOptionFloats({0.4}));
    config.set_key_value("printable_height", new ConfigOptionFloat(250.));
    config.set_key_value("printable_area", new ConfigOptionPoints({{0, 0}, {220, 0}, {220, 220}, {0, 220}}));
    config.set_key_value("belt_printer", new ConfigOptionBool(false));
    bundle.printers.load_preset("", "MPW hardware test", std::move(config), false);
    auto* local = bundle.printers.find_preset("MPW hardware test", false, true);
    REQUIRE(local != nullptr);
    PlatePrinterProfile plate{local->config, false};
    plate.remove_local_settings();
    bundle.printers.select_preset_by_name("MPW hardware test", true);

    auto& edited = bundle.printers.get_edited_preset().config;
    edited.opt_string("print_host", true) = "edited.example.test";
    REQUIRE(plate_print_host_config(&plate, bundle) == &edited);

    // An edited hardware preset must not override a captured plate. The
    // matching installed preset remains an acceptable fallback until it too
    // changes. Once neither matches, even an explicit agent must be rejected.
    const auto check_rejected = [&] {
        CHECK(plate_print_host_config(&plate, bundle) == nullptr);
        CHECK(plate_printer_agent_id(&plate, bundle).empty());
        REQUIRE(plate.config.option<ConfigOptionFloats>("nozzle_diameter") != nullptr);
        CHECK(plate.config.option<ConfigOptionFloats>("nozzle_diameter")->values.front() == 0.4);
    };
    SECTION("Nozzle diameter") {
        edited.set_key_value("nozzle_diameter", new ConfigOptionFloats({0.6}));
        REQUIRE(plate_print_host_config(&plate, bundle) == &local->config);
        local->config.set_key_value("nozzle_diameter", new ConfigOptionFloats({0.6}));
        check_rejected();
    }
    SECTION("Bed height") {
        edited.set_key_value("printable_height", new ConfigOptionFloat(180.));
        REQUIRE(plate_print_host_config(&plate, bundle) == &local->config);
        local->config.set_key_value("printable_height", new ConfigOptionFloat(180.));
        check_rejected();
    }
    SECTION("Bed polygon") {
        edited.set_key_value("printable_area", new ConfigOptionPoints({{0, 0}, {180, 0}, {180, 180}, {0, 180}}));
        REQUIRE(plate_print_host_config(&plate, bundle) == &local->config);
        local->config.set_key_value("printable_area", new ConfigOptionPoints({{0, 0}, {180, 0}, {180, 180}, {0, 180}}));
        check_rejected();
    }
    SECTION("Belt geometry") {
        edited.set_key_value("belt_printer", new ConfigOptionBool(true));
        REQUIRE(plate_print_host_config(&plate, bundle) == &local->config);
        local->config.set_key_value("belt_printer", new ConfigOptionBool(true));
        check_rejected();
    }
}

TEST_CASE("Moonraker resolves only the active preset's own address", "[PlatePrintContext][Regression][printer_agent][plate]")
{
    PresetBundle bundle;
    const auto install = [&](const std::string& name, const std::string& host, PartPlate& plate) {
        auto config = bundle.printers.default_preset().config;
        config.opt_string("printer_settings_id", true) = name;
        config.opt_string("printer_model", true) = name;
        config.opt_string("printer_agent", true) = MOONRAKER_PRINTER_AGENT_ID;
        config.set_deserialize_strict("printer_connection_mode", "printer_agent");
        config.opt_string("print_host", true) = host;
        PlatePrinterProfile profile{config, false};
        profile.remove_local_settings();
        bundle.printers.load_preset("", name, std::move(config), false);
        plate.set_printer_profile(std::move(profile));
    };
    PartPlate belt, ender, inherited;
    install("CR-30", "http://printer.example.test:7125", belt);
    install("Ender 3", "", ender);
    bundle.printers.select_preset_by_name("CR-30", true);
    REQUIRE(moonraker_target(&inherited, bundle) == "printer.example.test:7125");
    CHECK(moonraker_target(&ender, bundle).empty());

    bundle.printers.select_preset_by_name("Ender 3", true);
    REQUIRE(plate_printer_agent_id(&inherited, bundle) == MOONRAKER_PRINTER_AGENT_ID);
    CHECK(moonraker_target(nullptr, bundle).empty());
    CHECK(moonraker_target(&inherited, bundle).empty());
    CHECK(moonraker_target(&ender, bundle).empty());
    CHECK(moonraker_target(&belt, bundle) == "printer.example.test:7125");

    auto& edited = bundle.printers.get_edited_preset().config;
    edited.opt_string("print_host", true) = "https://printer.example.test";
    edited.opt_string("printhost_port", true) = "7126";
    CHECK(moonraker_target(&inherited, bundle) == "printer.example.test:7126");
    CHECK(moonraker_target(&ender, bundle) == "printer.example.test:7126");
    CHECK(moonraker_target(&belt, bundle) == "printer.example.test:7125");
    edited.opt_string("print_host", true).clear();
    CHECK(moonraker_target(&ender, bundle).empty());
    edited.opt_string("print_host", true) = "printer.example.test";
    edited.set_deserialize_strict("printer_connection_mode", "print_host");
    CHECK(moonraker_target(&inherited, bundle).empty());
}

TEST_CASE("Unbound plate only auto-selects a unique compatible physical printer", "[printer_agent][plate]")
{
    MachineObject p1s_a(nullptr, nullptr, "P1S A", "p1s-a", "192.0.2.1");
    MachineObject p1s_b(nullptr, nullptr, "P1S B", "p1s-b", "192.0.2.2");
    MachineObject other(nullptr, nullptr, "Other", "other", "192.0.2.3");
    MachineObject unknown(nullptr, nullptr, "Unknown", "unknown", "192.0.2.4");
    p1s_a.printer_type = "C11";
    p1s_b.printer_type = "C11";
    other.printer_type = "test-incompatible-model";
    unknown.printer_type.clear();

    CHECK(unique_compatible_plate_device("C11", {}) == nullptr);
    CHECK(unique_compatible_plate_device("", {&p1s_a}) == nullptr);
    CHECK(unique_compatible_plate_device("C11", {&other, &unknown, nullptr}) == nullptr);
    CHECK(unique_compatible_plate_device("C11", {&other, &p1s_a, &unknown, nullptr}) == &p1s_a);
    CHECK(unique_compatible_plate_device("C11", {&p1s_b, &other}) == &p1s_b);
    CHECK(unique_compatible_plate_device("C11", {&p1s_a, &p1s_b}) == nullptr);
    CHECK(unique_compatible_plate_device("C11", {&p1s_b, &p1s_a}) == nullptr);
}

TEST_CASE("Custom nozzle alternatives retain the local machine identity", "[plate][Regression]")
{
    PresetBundle bundle;
    Preset current(Preset::TYPE_PRINTER, "Local 0.4", false);
    current.config = bundle.printers.default_preset().config;
    current.config.opt_string("printer_model", true) = "Local cartesian";
    current.config.opt_string("print_host", true) = "http://test.invalid:8088";
    current.config.set_key_value("nozzle_diameter", new ConfigOptionFloats{0.4});
    Preset alternative = current;
    alternative.name = "Local 0.6";
    alternative.config.set_key_value("nozzle_diameter", new ConfigOptionFloats{0.6});
    CHECK(custom_nozzle_variant_peer(current, alternative));
    alternative.name = "Local 0.6 revision 2";
    CHECK(custom_nozzle_variant_peer(current, alternative));
    alternative.config.opt_string("print_host", true) = "http://different.invalid:8088";
    CHECK_FALSE(custom_nozzle_variant_peer(current, alternative));
    alternative = current;
    alternative.is_system = true;
    CHECK_FALSE(custom_nozzle_variant_peer(current, alternative));
    alternative = current;
    alternative.config.set("printable_height", 999.);
    CHECK_FALSE(custom_nozzle_variant_peer(current, alternative));
    // Bambu direct networking and BKBuddy can have the same blank host.
    current.config.opt_string("print_host", true) = "";
    current.config.opt_string("printer_agent", true) = "bkbuddy-connect";
    alternative = current;
    alternative.config.opt_string("printer_agent", true) = "";
    CHECK_FALSE(custom_nozzle_variant_peer(current, alternative));
    alternative = current;
    alternative.config.opt_string("printhost_apikey", true) = "synthetic-other-key";
    CHECK_FALSE(custom_nozzle_variant_peer(current, alternative));
    alternative = current;
    alternative.config.set_key_value("printer_connection_mode",
        new ConfigOptionEnum<PrinterConnectionMode>(PrinterConnectionMode::PrintHost));
    CHECK_FALSE(custom_nozzle_variant_peer(current, alternative));
    alternative = current;
    alternative.config.opt_string("print_host_webui", true) = "http://other.invalid";
    CHECK_FALSE(custom_nozzle_variant_peer(current, alternative));
    alternative = current;
    alternative.config.set_key_value("nozzle_diameter", new ConfigOptionFloats{0.6});
    CHECK(custom_nozzle_variant_peer(current, alternative));
}

TEST_CASE("Nozzle choices prefer the matching saved revision without guessing other presets", "[PlatePrinterProfile]")
{
    CHECK(preferred_nozzle_variant_peer("Evil-Ender-(0.4-hardened-steel)-3.4", "0.4", "0.6",
        {"Evil-Ender-(0.6-hardened-steel)-3.3", "Evil-Ender-(0.6-hardened-steel)-3.4", "Other test preset"})
        == "Evil-Ender-(0.6-hardened-steel)-3.4");
    CHECK(preferred_nozzle_variant_peer("My-P1S", "0.4", "0.6",
        {"My-P1S [0.6 mm]", "Other P1S"} ) == "My-P1S [0.6 mm]");
    CHECK(preferred_nozzle_variant_peer("My-P1S [0.6 mm]", "0.6", "0.4",
        {"My-P1S", "Other P1S"}) == "My-P1S");
    CHECK(preferred_nozzle_variant_peer("My-P1S [0.6 mm]", "0.6", "0.8",
        {"My-P1S [0.8 mm]", "Other P1S"}) == "My-P1S [0.8 mm]");
    CHECK(preferred_nozzle_variant_peer("My-P1S", "0.4", "0.6",
        {"Profile A", "Profile B"}).empty());
    CHECK(preferred_nozzle_variant_peer("My-P1S [0.6 mm]", "0.6", "0.4",
        {"My-P1S", "My-P1S [0.4 mm]"}).empty());
    CHECK(preferred_nozzle_variant_peer("Revision 10.4", "0.4", "0.6",
        {"Revision 10.6", "Other"}).empty());
    CHECK(preferred_nozzle_variant_peer("My-P1S", "0.4", "0.6", {"Only peer"}) == "Only peer");
}
