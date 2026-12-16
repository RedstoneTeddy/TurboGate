#version 430 core

uniform sampler2DArray uSprites; // Every sprite is one layer

in vec2 vTexCoords;
flat in uint vSprite;
out vec4 FragColor;

void main() {
    FragColor = texture(uSprites, vec3(vTexCoords, float(vSprite)));
}
