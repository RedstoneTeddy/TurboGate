// Uses common_vertex.glsl

layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aSize;
layout(location = 2) in uint aSprite;
layout(location = 3) in uint aRotation; // 0 = right, 1 = down, 2 = left, 3 = up

out vec2 vTexCoords;
flat out uint vSprite;

void main() {
    vec2 corner = Get_corner();
    gl_Position = Grid_to_screen(aPos + corner * aSize);
    vSprite = aSprite;

    vec2 uv = corner;
    if (aRotation == 1u) uv = vec2(corner.y, 1.0 - corner.x);
    if (aRotation == 2u) uv = 1.0 - corner;
    if (aRotation == 3u) uv = vec2(1.0 - corner.y, corner.x);
    vTexCoords = uv;
}
