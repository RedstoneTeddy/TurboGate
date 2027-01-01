#pragma once

#include "../data_classes/data_circuit.hpp"
#include "../data_classes/data_editor.hpp"
#include "canvas_types.hpp"
#include "font.hpp"

namespace render {
    // Converts a module into shapes. This is only needed after the module was changed, not every frame.
    CanvasScene Build_scene(const dCircuit::Project& project, const dCircuit::Module& module, const Font& font, const SceneOptions& options = {});

    // While the user drags something, the scene is split in two. So only the small part has to be built again in every step.
    CanvasScene Build_scene_without(const dCircuit::Project& project, const dCircuit::Module& module, const Font& font, const dEditor::MovingParts& moving,
                                    const SceneOptions& options = {});
    CanvasScene Build_moving_scene(const dCircuit::Project& project, const dCircuit::Module& module, const Font& font, const dEditor::MovingParts& moving,
                                   const SceneOptions& options = {});
}
