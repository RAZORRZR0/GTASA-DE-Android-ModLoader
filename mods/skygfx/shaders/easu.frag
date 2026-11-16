#version 450
// AMD FidelityFX FSR 1 EASU (ffx_fsr1.h, MIT, see ffx_LICENSE.txt): edge-adaptive upscale of UE's low-resolution
// frame to the screen. p0 = input viewport size, input texture size; p1 = output size.
#extension GL_GOOGLE_include_directive : require
layout(push_constant) uniform P { vec4 p0; vec4 p1; vec4 p2; } pc;
layout(set = 0, binding = 0) uniform sampler2D T;
layout(location = 0) out vec4 o;
#define A_GPU 1
#define A_GLSL 1
#include "ffx_a.h"
#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p) { return textureGather(T, p, 0); }
AF4 FsrEasuGF(AF2 p) { return textureGather(T, p, 1); }
AF4 FsrEasuBF(AF2 p) { return textureGather(T, p, 2); }
#include "ffx_fsr1.h"
void main() {
    AU4 c0, c1, c2, c3;
    FsrEasuCon(c0, c1, c2, c3, pc.p0.x, pc.p0.y, pc.p0.z, pc.p0.w, pc.p1.x, pc.p1.y);
    AF3 c;
    FsrEasuF(c, AU2(gl_FragCoord.xy), c0, c1, c2, c3);
    o = vec4(c, 1.0);
}
