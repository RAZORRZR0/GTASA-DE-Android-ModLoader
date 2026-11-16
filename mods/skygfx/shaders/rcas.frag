#version 450
// AMD FidelityFX FSR 1 RCAS (ffx_fsr1.h, MIT, see ffx_LICENSE.txt): sharpens the EASU result. p1.z = sharpness in
// stops (0 = sharpest).
#extension GL_GOOGLE_include_directive : require
layout(push_constant) uniform P { vec4 p0; vec4 p1; vec4 p2; } pc;
layout(set = 0, binding = 0) uniform sampler2D T;
layout(location = 0) out vec4 o;
#define A_GPU 1
#define A_GLSL 1
#include "ffx_a.h"
#define FSR_RCAS_F 1
AF4 FsrRcasLoadF(ASU2 p) { return texelFetch(T, p, 0); }
void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}
#include "ffx_fsr1.h"
void main() {
    AU4 con;
    FsrRcasCon(con, pc.p1.z);
    AF3 c;
    FsrRcasF(c.r, c.g, c.b, AU2(gl_FragCoord.xy), con);
    o = vec4(c, 1.0);
}
