#pragma once

#include "test_tools.hpp"

#include "../circuit/pins.hpp"
#include "../editor/actions.hpp"
#include "../editor/document.hpp"

// Uses a ModuleEditor like a real user with a mouse, just without a window

const double WIRE_REACH = 0.3;

inline dEditor::Point To_point(const dCircuit::GridPos& pos) {
    return dEditor::Point{static_cast<double>(pos.x), static_cast<double>(pos.y)};
}

inline void Click(editor::ModuleEditor& module_editor, const dEditor::Point& point, bool keep = false) {
    module_editor.Mouse_move(point);
    module_editor.Mouse_down(point, WIRE_REACH, keep);
    module_editor.Mouse_up(point, keep);
}

inline void Drag(editor::ModuleEditor& module_editor, const dEditor::Point& from, const dEditor::Point& to) {
    module_editor.Mouse_move(from);
    module_editor.Mouse_down(from, WIRE_REACH, false);
    for (int i = 1; i <= 10; i++) {
        module_editor.Mouse_move(dEditor::Point{from.x + (to.x - from.x) * i / 10.0, from.y + (to.y - from.y) * i / 10.0});
    }
    module_editor.Mouse_up(to, false);
}

// Takes a component from the library and places it. Returns its id.
inline dCircuit::ComponentId Place(editor::Document& document, editor::ModuleEditor& module_editor, dCircuit::ComponentType type, const dEditor::Point& middle) {
    module_editor.Start_floating(editor::Create_fragment(module_editor.Get_module(), type));
    Click(module_editor, middle);
    Check("The new component is selected", module_editor.Get_selection().components.size() == 1);
    document.Update();
    return *module_editor.Get_selection().components.begin();
}

inline dCircuit::GridPos Get_pos(const editor::Document& document, const editor::ModuleEditor& module_editor, const dCircuit::PinRef& pin) {
    return circuit::Find_pin(document.Get_project(), module_editor.Get_module(), pin).value().pos;
}

inline void Draw_wire(editor::Document& document, editor::ModuleEditor& module_editor, const dCircuit::PinRef& from, const dCircuit::PinRef& to) {
    const std::size_t wire_count = module_editor.Get_module().wires.size();
    Drag(module_editor, To_point(Get_pos(document, module_editor, from)), To_point(Get_pos(document, module_editor, to)));
    Check("The wire is connected", module_editor.Get_module().wires.size() == wire_count + 1 && module_editor.Get_mode() == dEditor::Mode::IDLE);
}
