#version 450

layout(location = 0) in vec3 inNormal;
layout(location = 1) in vec3 inViewDir;
layout(location = 2) in vec3 inColor;
layout(location = 3) in vec3 inLightDir;
layout(location = 4) in vec2 inUv;

layout(location = 0) out vec4 outColor;

void main() {
    vec3 N = normalize(inNormal);
    vec3 V = normalize(inViewDir);
    vec3 L = normalize(inLightDir);
    float ndl = clamp(dot(N, L), 0.0, 1.0);
    float ndv = clamp(dot(N, V), 0.0, 1.0);
    vec3 H = normalize(L + V);
    float ndh = clamp(dot(N, H), 0.0, 1.0);

    // Dual-frequency anodized energy banding + Fresnel cyan rim + warm GGX-like specular
    float band = 0.78 + 0.22 * sin(inUv.x * 28.0 + sin(inUv.y * 14.0) * 1.4);
    float spec = pow(ndh, 56.0) * 1.9;
    float spec_broad = pow(ndh, 12.0) * 0.32;
    float fresnel = pow(1.0 - ndv, 3.0);
    float rim = smoothstep(0.18, 0.92, fresnel) * 0.95;

    vec3 baseCol = inColor * band;
    vec3 diffuse = baseCol * (0.14 + ndl * 1.15);
    vec3 col = diffuse + vec3(1.0, 0.92, 0.80) * (spec + spec_broad) + vec3(0.14, 0.88, 1.18) * rim;
    outColor = vec4(col, 1.0);
}
