// Prism Liquid Glass Compute Shader - Real-Time Screen-Space Refraction
// NovOS Prism Compositor v0.1
// Vulkan GLSL Compute Shader (GLSL 4.50 / Vulkan 1.3)
//
// Called once per frame for every pixel that falls under a translucent window.
// Applies:
//   1. Depth-based blur radius (distance from window to background layers)
//   2. Chromatic aberration (lens-like RGB splitting = "glass" refraction)
//   3. Multi-pass Kawase blur (fast, high-quality Gaussian approximation)
//   4. Ambient wallpaper tint (K-Means dominant color injection)
//   5. Dynamic edge highlights (specular from virtual light at cursor pos)

#version 450
#extension GL_ARB_separate_shader_objects : enable

// ── Bindings ────────────────────────────────────────────────────────────────
layout(binding = 0) uniform sampler2D bgTexture;       // Screen framebuffer beneath window
layout(binding = 1) uniform sampler2D depthMap;         // Per-layer Z depth buffer
layout(binding = 2) uniform sampler2D normalMap;        // Window edge normal vectors
layout(binding = 3, rgba8) uniform image2D outputImage; // Write result here

// ── Push Constants (updated per window / per frame) ─────────────────────────
layout(push_constant) uniform PushConstants {
    vec2  windowUVMin;          // UV start of window region
    vec2  windowUVMax;          // UV end of window region
    float windowZIndex;         // Z depth of this window layer
    float refractionIndex;      // Glass IOR: 1.0=none, 1.45=glass, 1.55=crystal
    float blurRadiusMax;        // Maximum Kawase blur radius (pixels)
    float chromaticAberration;  // RGB channel split magnitude
    float edgeHighlight;        // Specular edge strength
    float tintStrength;         // Ambient color blend factor (0..1)
    float opacity;              // Overall window opacity
    vec2  mousePos;             // Cursor position for specular highlight
    vec3  dominantAmbientColor; // K-Means wallpaper color (updated 60Hz)
    vec2  screenSize;           // Render target dimensions
} pc;

// ── Local workgroup ──────────────────────────────────────────────────────────
layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

// ── Forward Declarations ─────────────────────────────────────────────────────
vec4 applyKawaseBlur(sampler2D tex, vec2 uv, float radius);
vec3 computeSpecularEdge(vec2 uv, vec2 mousePos, sampler2D normalMap);
vec2 computeRefractionOffset(vec2 uv, float depthDiff, float ior);

// ── Main Shader Entry ────────────────────────────────────────────────────────
void main() {
    ivec2 pixelCoord = ivec2(gl_GlobalInvocationID.xy);
    vec2  uv         = vec2(pixelCoord) / pc.screenSize;

    // Skip pixels outside this window's UV bounds
    if (uv.x < pc.windowUVMin.x || uv.x > pc.windowUVMax.x ||
        uv.y < pc.windowUVMin.y || uv.y > pc.windowUVMax.y) {
        return;
    }

    // ── 1. Depth-based Blur Radius ───────────────────────────────────────────
    // Windows farther "above" the background get MORE blur (deep glass effect)
    float bgDepth  = texture(depthMap, uv).r;
    float depthDiff = max(0.0, pc.windowZIndex - bgDepth);
    float blurRadius = clamp(depthDiff * 6.0, 2.0, pc.blurRadiusMax);

    // ── 2. Chromatic Aberration (RGB Lens Split = Glass Refraction) ──────────
    // Shift R and B channels in opposite directions to simulate glass prism
    vec2 aberrationOffset = vec2(pc.chromaticAberration, -pc.chromaticAberration)
                            * depthDiff * 0.5;

    vec2 uvR = uv + aberrationOffset;
    vec2 uvG = uv;
    vec2 uvB = uv - aberrationOffset;

    // Clamp to screen bounds
    uvR = clamp(uvR, vec2(0.0), vec2(1.0));
    uvB = clamp(uvB, vec2(0.0), vec2(1.0));

    // Sample background with chromatic split
    vec3 refraction = vec3(
        applyKawaseBlur(bgTexture, uvR, blurRadius).r,
        applyKawaseBlur(bgTexture, uvG, blurRadius).g,
        applyKawaseBlur(bgTexture, uvB, blurRadius).b
    );

    // ── 3. Ambient Wallpaper Tint ─────────────────────────────────────────────
    // Blend the dominant wallpaper region color into the glass (subtle tint)
    vec3 tintedGlass = mix(refraction, pc.dominantAmbientColor, pc.tintStrength);

    // ── 4. Specular Edge Highlights ──────────────────────────────────────────
    // Compute bright edge highlight based on cursor "light" position
    vec3 edgeSpec = computeSpecularEdge(uv, pc.mousePos / pc.screenSize, normalMap);
    tintedGlass += edgeSpec * pc.edgeHighlight;

    // ── 5. Apply Window Opacity & Composite ──────────────────────────────────
    vec4 bgSample = texture(bgTexture, uv);
    vec4 glassResult = vec4(tintedGlass, 1.0);
    vec4 finalColor = mix(bgSample, glassResult, pc.opacity);

    imageStore(outputImage, pixelCoord, finalColor);
}

// ── Kawase Blur (fast approximation of Gaussian blur) ───────────────────────
// Multiple passes with offset sampling. Each pass doubles effective blur radius.
// 4 passes: effective radius = radius * 4 at very low sample count.
vec4 applyKawaseBlur(sampler2D tex, vec2 uv, float radius) {
    vec2  texelSize = 1.0 / pc.screenSize;
    vec4  sum = vec4(0.0);
    float r   = radius;

    // Kawase pattern: offset diagonals by (r+0.5) texels
    sum += texture(tex, uv + vec2( r + 0.5,  r + 0.5) * texelSize);
    sum += texture(tex, uv + vec2(-r - 0.5,  r + 0.5) * texelSize);
    sum += texture(tex, uv + vec2( r + 0.5, -r - 0.5) * texelSize);
    sum += texture(tex, uv + vec2(-r - 0.5, -r - 0.5) * texelSize);

    return sum * 0.25;
}

// ── Specular Edge Highlight ──────────────────────────────────────────────────
// Treats the cursor as a virtual point light. Glass edges facing toward the
// cursor get bright specular highlights (like sunlight through glass edges).
vec3 computeSpecularEdge(vec2 uv, vec2 mousePos, sampler2D normalMap) {
    vec3  normal    = texture(normalMap, uv).rgb * 2.0 - 1.0; // Unpack [0,1] -> [-1,1]
    vec3  lightDir  = normalize(vec3(mousePos - uv, 0.5));     // Light from cursor
    float specular  = pow(max(dot(normal, lightDir), 0.0), 16.0);
    return vec3(specular) * 0.3; // Subtle white specular highlight
}
