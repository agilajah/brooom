#version 450
layout(location = 0) in vec3 inNormal;
layout(location = 1) in vec3 inViewDir;
layout(location = 2) in vec3 inColor;
layout(location = 3) in vec3 inLightDir;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 N = normalize(inNormal);
    vec3 V = normalize(inViewDir);
    vec3 L = normalize(inLightDir);
    float ndl = clamp(dot(N, L), 0.0, 1.0);
    vec3 H = normalize(L + V);
    float ndh = clamp(dot(N, H), 0.0, 1.0);
    float spec = pow(ndh, 48.0) * 1.4;
    float rim = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 3.0) * 0.75;
    vec3 diffuse = inColor * (0.14 + ndl * 1.15);
    vec3 col = diffuse + vec3(1.0, 0.94, 0.84) * spec + vec3(0.18, 0.85, 1.0) * rim;
    outColor = vec4(col, 1.0);
}
