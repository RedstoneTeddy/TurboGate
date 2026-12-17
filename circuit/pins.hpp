#pragma once

#include <optional>
#include <string>
#include <vector>

#include "../data_classes/data_circuit.hpp"

namespace circuit {

    // Everything here is in grid units. The pins include the position and rotation of the component.
    dCircuit::GridPos Get_size(const dCircuit::Project& project, const dCircuit::Component& component); // Without rotation
    dCircuit::GridPos Get_rotated_size(const dCircuit::Project& project, const dCircuit::Component& component); // How much space it needs on the canvas
    std::vector<dCircuit::PinInfo> Get_pins(const dCircuit::Project& project, const dCircuit::Component& component); // Inputs first

    int Get_group_title_height(const dCircuit::GridPos& size); // "size" is the size of the group

    // Where the picture of a screen is inside of its box, without rotation
    struct ScreenPicture {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };
    ScreenPicture Get_screen_picture(const dCircuit::ScreenSettings& settings);

    // A comment
    const float COMMENT_TEXT_SIZE = 1.1f;
    const float COMMENT_LINE_HEIGHT = 1.5f;
    const float COMMENT_MARGIN = 0.6f; // Left and right of the text
    std::vector<std::string> Split_lines(const std::string& text); // At least one, it can be empty

    // Returns nothing if the component or the pin does not exist
    std::optional<dCircuit::PinInfo> Find_pin(const dCircuit::Project& project, const dCircuit::Module& module, const dCircuit::PinRef& ref);

    struct WirePins { // Both ends of a wire
        dCircuit::PinInfo from;
        dCircuit::PinInfo to;
    };
    std::optional<WirePins> Find_wire_pins(const dCircuit::Project& project, const dCircuit::Module& module, const dCircuit::Wire& wire); // Nothing if one of them does not exist

    // The MODULE_INPUTs or MODULE_OUTPUTs of a module, from top to bottom
    std::vector<const dCircuit::Component*> Get_ports(const dCircuit::Module& module, dCircuit::PinDirection direction);
}
