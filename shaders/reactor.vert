#version 450

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;
layout(location = 3) in vec2 inUv;

layout(push_constant) uniform Push {
    vec4 mvp_c0;
    vec4 mvp_c1;
    vec4 mvp_c2;
    vec4 mvp_c3;
    vec4 light_dir;
    vec4 params;
} pc;

layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec3 outViewDir;
layout(location = 2) out vec3 outColor;
layout(location = 3) out vec3 outLightDir;
layout(location = 4) out vec2 outUv;

void main() {
    vec4 clipPos = pc.mvp_c0 * inPos.x + pc.mvp_c1 * inPos.y + pc.mvp_c2 * inPos.z + pc.mvp_c3;
    gl_Position = clipPos;
    outNormal = inNormal;
    outViewDir = normalize(vec3(0.0, 1.5, 6.2) - inPos);
    outColor = inColor;
    outLightDir = normalize(pc.light_dir.xyz);
    outUv = inUv;
}
