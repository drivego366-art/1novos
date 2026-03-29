# TASK 3: LIQUID GLASS UI COMPOSITOR

## 1. ARCHITECTURE DECISION
**Compositor: Prism (Vulkan-Native)**
NovOS utilizes Prism, a ground-up UI compositor built natively on Vulkan. It completely discards the legacy 2D drawing paradigms (like X11 or GDI) and treats the entire operating system Desktop Environment as a 3D scene graph running at 120Hz+. 

**Justification:**
- **Zero-lag Pipeline (Feature 30):** The compositor runs asynchronously on a dedicated GPU compute queue and a pinned Real-Time (RT) P-core thread. It never blocks waiting for an application to finish rendering a frame.
- **True Layered Glass (Features 16, 17, 19):** Fake blur (like Windows Mica or macOS frosted glass) captures a static wallpaper and blurs it. Prism uses real-time screen-space refraction and variable depth-of-field compute shaders. Windows cast soft shadows on windows behind them, and ambient light reflects off the edges of windows.

## 2. TECHNICAL SPEC
**Rendering Pipeline & 120Hz Target (Features 24, 30)**
- **Direct Scanout:** Full-screen applications bypassing the compositor (for gaming) are passed directly to the display controller.
- **Asynchronous Reprojection:** If an app drops a frame while the user is resizing or moving the window, Prism uses motion-vector reprojection to stretch and warp the last known good frame of the app, guaranteeing the window motion itself remains a perfectly smooth 120fps. 

**Physics Engine for Window Motion (Features 21, 23, 29)**
- Windows are simulated as rigid bodies in a 2D physics space with mass, velocity, and spring-damper constraints.
- When dragged, a window possesses momentum. Releasing it causes it to slightly glide and decelerate gracefully.
- Hitting the edge of the screen causes a soft, spring-based "bounce," not a hard pixel-perfect crash.
- Resizing is non-linear; the dragged corner acts as a pulling force, and the window layout engine interpolates at 120Hz.

**Dynamic Material & Wallpaper Tinting (Features 22, 28, 26)**
- A background compute shader samples the framebuffer directly beneath any transparent window.
- It applies a fast K-Means clustering algorithm to find the dominant color pallet of the obscured pixels.
- This color is injected as an ambient light source into the glass shader of the window, dynamically tinting the border and background of the app. It updates 60 times a second as the window is moved.
- Dark/Light mode blends are driven by this material param; transitioning between modes is an interpolated 2-second animation where light naturally fades to dark.

## 3. PSEUDOCODE / SHADER LOGIC
```glsl
// Prism Liquid Glass Compute Shader (Simplified)
#version 450
layout(binding = 0) uniform sampler2D bgTexture;      // Screen behind window
layout(binding = 1) uniform sampler2D depthMap;       // Z-depth of windows
layout(binding = 2) uniform vec3 dominantAmbientColor; 

vec4 computeLiquidGlass(vec2 uv, float windowZIndex) {
    // 1. Calculate blur radius based on distance between this window and bg
    float depthDiff = windowZIndex - texture(depthMap, uv).z;
    float blurRadius = clamp(depthDiff * 5.0, 2.0, 24.0); // Feature 19
    
    // 2. Sample background with chromatic aberration (refraction effect)
    vec2 offset = vec2(0.002, -0.002) * depthDiff; // Simulated lens distortion
    vec3 refraction = vec3(
        texture(bgTexture, uv + offset).r,
        texture(bgTexture, uv).g,
        texture(bgTexture, uv - offset).b
    );
    
    // 3. Apply Multi-pass Gaussian blur to refraction
    vec4 blurredBg = applyKawaseBlur(refraction, blurRadius);
    
    // 4. Mix with ambient wallpaper tint (Feature 22)
    vec4 tintedGlass = mix(blurredBg, vec4(dominantAmbientColor, 1.0), 0.2);
    
    // 5. Add dynamic edge highlights (Feature 17)
    vec3 lightReflect = computeSpecularEdge(uv, mousePos); 
    
    return tintedGlass + vec4(lightReflect, 0.0);
}
```

## 4. PERFORMANCE TARGETS
- **Frame Render Time:** Strictly < 8.33ms (120Hz) or < 6.94ms (144Hz).
- **GPU Overhead:** The entire compositor must consume < 5% of a modern mid-range GPU (e.g., RTX 4060) while rendering full transparency effects.
- **VRAM Footprint:** < 200MB for the composite buffer and physics textures.

## 5. RISKS + MITIGATIONS
- **Risk:** High GPU usage draining laptop battery or causing fans to spin up just on the desktop.
  - *Mitigation:* Adaptive feature scaling. When dropping to battery power, Prism falls back to a simpler shader: disabling chromatic aberration, static pre-baked blur, and limiting UI updates to 60Hz.
- **Risk:** Input lag introduced by physics-based window dragging.
  - *Mitigation:* The grab action is immediate. The spring physics apply to the *easing* of the window tailing the cursor, ensuring the cursor itself never visually disconnects from the title bar.

## 6. DEPENDENCIES
- **Power + Device Management (Task 9):** Requires tight integration for the adaptive refresh rate system (Feature 88), dropping the compositor to 24Hz when the screen is idle.
- **Kernel Scheduler (Task 1):** Prism threads require the highest Real-Time priority class, strictly pinned to CPU P-cores.
