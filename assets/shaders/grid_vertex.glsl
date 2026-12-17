// Uses common_vertex.glsl

out vec2 vGridPos;

void main() {
    // One quad over the whole canvas
    vec2 corner = Get_corner();
    vGridPos = uCenter + (corner - 0.5) * uCanvasSize / uZoom;
    gl_Position = Grid_to_screen(vGridPos);
}
