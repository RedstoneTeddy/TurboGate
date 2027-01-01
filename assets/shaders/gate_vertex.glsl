// Uses common_vertex.glsl

layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aSize;
layout(location = 2) in uint aSprite;
layout(location = 3) in uint aRotation; // 0 = right, 1 = down, 2 = left, 3 = up

out vec2 vLocal; // In grid units, inside of the gate without rotation. (0, 0) is its top left corner.
flat out uint vShape;

void main() {
    vec2 corner = Get_corner();
    gl_Position = Grid_to_screen(aPos + corner * aSize);
    vShape = aSprite;

    vec2 uv = corner;
    if (aRotation == 1u) uv = vec2(corner.y, 1.0 - corner.x);
    if (aRotation == 2u) uv = 1.0 - corner;
    if (aRotation == 3u) uv = vec2(1.0 - corner.y, corner.x);
    vec2 size = aRotation % 2u == 1u ? aSize.yx : aSize;
    vLocal = uv * size;
}
