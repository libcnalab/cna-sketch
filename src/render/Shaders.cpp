// SPDX-License-Identifier: MIT
#include "render/Shaders.hpp"

namespace sketch::shaders
{
    namespace
    {
        std::string head(bool es) { return es ? "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n" : "#version 330 core\n"; }

        // Everything that is drawn can be cut and be in fog.
        const char* const COMMON = R"(
uniform int CutCount;
uniform vec4 Cut0;
uniform vec4 Cut1;
uniform vec4 Cut2;
uniform vec4 Cut3;
uniform int FogOn;
uniform vec2 FogRange;
uniform vec4 FogColor;
uniform vec4 Forward; // w: 1 without perspective
uniform vec4 Veil;       // the color of the ground; a: how much of it covers what is on its other side
uniform float EyeHeight; // above the ground
uniform vec4 Behind;     // the color of the background
uniform vec4 Above;      // that of the sky; a: whether there is one
uniform float SkyTop;    // how far up the picture goes, one unit ahead
vec3 faded(vec3 color, vec3 p, float fade)
{
    // Towards what is behind the model, as if one could see through a little.
    if (fade <= 0.0) return color;
    float up = Forward.w > 0.5 ? Forward.z : p.z / max(dot(p, Forward.xyz), 1e-3);
    vec3 back = up >= 0.0 && Above.a > 0.0 ? mix(mix(Above.rgb, vec3(1.0), 0.75), Above.rgb, clamp(up / SkyTop, 0.0, 1.0)) : Behind.rgb;
    return mix(color, back, fade);
}
bool isCut(vec3 p)
{
    vec4 at = vec4(p, 1.0);
    return (CutCount > 0 && dot(at, Cut0) > 0.0) || (CutCount > 1 && dot(at, Cut1) > 0.0) || (CutCount > 2 && dot(at, Cut2) > 0.0) || (CutCount > 3 && dot(at, Cut3) > 0.0);
}
vec3 fogged(vec3 color, vec3 p)
{
    if (FogOn == 0) return color;
    float d = Forward.w > 0.5 ? dot(p, Forward.xyz) : length(p);
    return mix(color, FogColor.rgb, clamp((d - FogRange.x) / max(FogRange.y - FogRange.x, 1e-3), 0.0, 1.0));
}
vec3 veiled(vec3 color, vec3 p)
{
    // What lies in the ground, but for what numbers of single precision leave of it, is on this side.
    float beyond = -sign(EyeHeight) * (p.z + EyeHeight);
    return Veil.a > 0.0 && beyond > 0.05 + length(p) * 2e-6 ? mix(color, Veil.rgb, Veil.a) : color;
}
)";
    }

    Program faces(bool es)
    {
        return {head(es) + R"(
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aFlat;
layout(location = 3) in vec4 aPlace;
layout(location = 4) in vec2 aDepth;
uniform mat4 ToEye;
uniform mat4 ToClip;
uniform mat4 ToNormal;
out vec3 vPosition;
out vec3 vNormal;
out vec3 vFlat;
out vec4 vPlace;
out vec2 vDepth;
void main()
{
    vec4 p = ToEye * vec4(aPosition, 1.0);
    vPosition = p.xyz;
    vNormal = mat3(ToNormal) * aNormal;
    vFlat = mat3(ToNormal) * aFlat;
    vPlace = aPlace;
    vDepth = aDepth;
    gl_Position = ToClip * p;
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
}
)",
                head(es) + COMMON + R"(
in vec3 vPosition;
in vec3 vNormal;
in vec3 vFlat;
in vec4 vPlace;
in vec2 vDepth; // of textures in perspective
out vec4 oColor;
uniform vec4 FrontColor;
uniform vec4 BackColor;
uniform int FrontTextured;
uniform int BackTextured;
uniform int FrontHoles; // what is half there or less is not there, the rest is solid
uniform int BackHoles;
uniform vec2 FrontTile;
uniform vec2 BackTile;
uniform sampler2D FrontMap;
uniform sampler2D BackMap;
uniform sampler2D ShadowMap;
uniform int ShadowOn;
uniform mat4 ToShadow;
uniform float ShadowTexel;
uniform vec3 Light;
uniform float Ambient;
uniform float Diffuse;
uniform float Fade;
uniform int GroundShadow;
float depthAt(vec2 at)
{
    vec4 c = texture(ShadowMap, at);
    return dot(c.rgb, vec3(1.0, 1.0 / 255.0, 1.0 / 65025.0));
}
float lit(vec3 p, float slope)
{
    vec4 s = ToShadow * vec4(p, 1.0);
    vec2 at = s.xy * 0.5 + 0.5;
    if (at.x <= 0.0 || at.y <= 0.0 || at.x >= 1.0 || at.y >= 1.0) return 1.0;
    // Behind everything that casts a shadow the empty places of the map still have to let the light through.
    float z = min(s.z, 1.0) - 0.0004 - ShadowTexel * 1.5 * slope;
    float sum = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            sum += z > depthAt(at + vec2(float(x), float(y)) * ShadowTexel) ? 0.0 : 1.0;
    return sum / 9.0;
}
void main()
{
    if (isCut(vPosition)) discard;
    if (GroundShadow == 1)
    {
        oColor = vec4(0.0, 0.0, 0.0, (1.0 - lit(vPosition, 1.0)) * (1.0 - Ambient));
        return;
    }
    vec3 toEye = Forward.w > 0.5 ? -Forward.xyz : -vPosition;
    bool front = dot(vFlat, toEye) > 0.0;
    vec4 color = front ? FrontColor : BackColor;
    if (front && FrontTextured == 1) color = texture(FrontMap, vPlace.xy / vDepth.x / FrontTile) * vec4(1.0, 1.0, 1.0, FrontColor.a);
    if (!front && BackTextured == 1) color = texture(BackMap, vPlace.zw / vDepth.y / BackTile) * vec4(1.0, 1.0, 1.0, BackColor.a);
    if ((front ? FrontHoles : BackHoles) == 1)
    {
        float solid = front ? FrontColor.a : BackColor.a;
        if (color.a < 0.5 * solid) discard;
        color.a = solid;
    }
    if (color.a < 0.004) discard;
    vec3 n = normalize(front ? vNormal : -vNormal);
    float toLight = max(dot(n, Light), 0.0);
    // The map holds the flat faces, whatever the normals say: they decide how far a point must keep from itself.
    float flatLight = abs(dot(normalize(vFlat), Light));
    float sun = ShadowOn == 1 && toLight > 0.0 ? lit(vPosition, 1.7 * sqrt(max(0.0, 1.0 - flatLight * flatLight)) / max(flatLight, 0.05)) : 1.0;
    vec3 shaded = color.rgb * min(Ambient + Diffuse * toLight * sun, 1.0);
    shaded = veiled(faded(fogged(shaded, vPosition), vPosition, Fade), vPosition);
    oColor = vec4(shaded, color.a);
}
)"};
    }

    Program edges(bool es)
    {
        return {head(es) + R"(
layout(location = 0) in vec3 aFrom;
layout(location = 1) in vec3 aTo;
layout(location = 2) in vec3 aFirst;  // from the edge into its first face
layout(location = 3) in vec3 aSecond;
layout(location = 4) in vec4 aInfo;   // which end, which side, kind, width (below 0: dashed, or dotted if the kind is, too)
layout(location = 5) in vec4 aColor;
uniform mat4 ToEye;
uniform mat4 ToClip;
uniform vec2 Viewport;
uniform vec4 Forward;
uniform vec4 EdgeColor;
uniform int EdgeColors;
uniform float Width;
uniform float ProfileWidth;
uniform float Extension;
uniform float Pull;
uniform vec3 DepthCue; // nearest, farthest, width; 0 for none
uniform float Stub;    // only the ends are drawn, this long and this wide; 0 for all
uniform float Shake;   // which of the strokes of a line drawn by hand; 0 for a straight one
out vec3 vPosition;
out vec4 vColor;
out vec3 vAlong; // pixels from the beginning, w for dividing by it, and the length
flat out float vDashed;
vec2 shaken(vec3 at, float salt)
{
    vec2 h = vec2(dot(at, vec3(0.0127, 0.0311, 0.0747)), dot(at, vec3(0.0269, 0.0183, 0.0113))) + Shake * vec2(1.7, 3.1) + salt;
    return (fract(sin(h) * 4375.85) - 0.5) * 3.6;
}
void main()
{
    vec3 a = (ToEye * vec4(aFrom, 1.0)).xyz, b = (ToEye * vec4(aTo, 1.0)).xyz;
    vec3 along = b - a;
    vec3 side = cross(along, Forward.w > 0.5 ? -Forward.xyz : -a);
    float first = dot(mat3(ToEye) * aFirst, side), second = dot(mat3(ToEye) * aSecond, side);
    float kind = aInfo.z;
    // An outline: both faces are on the same side of what is seen along the edge.
    bool outline = kind > 0.5 && kind < 1.5;
    if (kind < 0.5 || kind > 1.5) outline = first * second > 0.0;
    if (kind > 1.5 && (!outline || ProfileWidth <= 0.0))
    {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        vPosition = a; vColor = vec4(0.0); vAlong = vec3(0.0); vDashed = 0.0;
        return;
    }
    vec4 ca = ToClip * vec4(a, 1.0), cb = ToClip * vec4(b, 1.0);
    if (Forward.w < 0.5)
    {
        const float least = 0.01;
        if (ca.w < least && cb.w < least) ca = cb = vec4(2.0, 2.0, 2.0, 1.0);
        else if (ca.w < least) { float t = (least - ca.w) / (cb.w - ca.w); ca = mix(ca, cb, t); a = mix(a, b, t); }
        else if (cb.w < least) { float t = (least - cb.w) / (ca.w - cb.w); cb = mix(cb, ca, t); b = mix(b, a, t); }
    }
    if (aInfo.w != 0.0)
    {
        // Dashes are counted in pixels from the beginning. Near the eye that would be so far outside that they could not be told apart.
        const float around = 8.0;
        float from = 0.0, to = 1.0;
        for (int i = 0; i < 4; ++i)
        {
            float way = i % 2 == 0 ? 1.0 : -1.0;
            float ia = around * ca.w + way * (i < 2 ? ca.x : ca.y), ib = around * cb.w + way * (i < 2 ? cb.x : cb.y);
            if (ia < 0.0 && ib < 0.0) to = -1.0;
            else if (ia < 0.0) from = max(from, ia / (ia - ib));
            else if (ib < 0.0) to = min(to, ia / (ia - ib));
        }
        if (from < to)
        {
            vec4 na = mix(ca, cb, from), nb = mix(ca, cb, to);
            vec3 ma = mix(a, b, from), mb = mix(a, b, to);
            ca = na; cb = nb; a = ma; b = mb;
        }
        else ca = cb = vec4(2.0, 2.0, 2.0, 1.0);
    }
    vec2 pa = ca.xy / ca.w * Viewport * 0.5, pb = cb.xy / cb.w * Viewport * 0.5;
    bool ofModel = aInfo.w == 0.0;
    if (Shake > 0.0 && ofModel)
    {
        vec2 sa = shaken(aFrom, 0.0), sb = shaken(aTo, 5.0);
        pa += sa; pb += sb;
        ca.xy += sa / (Viewport * 0.5) * ca.w; cb.xy += sb / (Viewport * 0.5) * cb.w;
    }
    float reach = length(pb - pa);
    vec2 d = reach > 1e-4 ? (pb - pa) / reach : vec2(1.0, 0.0);
    bool atEnd = aInfo.x > 0.5;
    vec4 p = atEnd ? cb : ca;
    vPosition = atEnd ? b : a;
    float width = aInfo.w != 0.0 ? abs(aInfo.w) : (outline && ProfileWidth > 0.0 ? ProfileWidth : Width);
    if (DepthCue.z > 0.0)
    {
        float far = Forward.w > 0.5 ? dot(vPosition, Forward.xyz) : length(vPosition);
        width = mix(DepthCue.z, 1.0, clamp((far - DepthCue.x) / max(DepthCue.y - DepthCue.x, 1e-3), 0.0, 1.0));
    }
    if (Stub > 0.0 && ofModel) width = Stub * 0.5;
    float beyond = aInfo.w != 0.0 ? 0.0 : (Extension > 0.0 ? Extension : max(0.0, width * 0.5 - 0.5));
    vec2 shift = vec2(-d.y, d.x) * aInfo.y * width * 0.5 + d * (atEnd ? beyond : -beyond);
    p.xy += shift / (Viewport * 0.5) * p.w;
    // What goes beyond the end goes on in depth, too; else it would lie before or behind a line that does not.
    p.z += (cb.z / cb.w - ca.z / ca.w) / max(reach, 1.0) * (atEnd ? beyond : -beyond) * p.w;
    p.z = clamp(p.z - Pull * p.w, 0.0, p.w);
    p.z = 2.0 * p.z - p.w;
    gl_Position = p;
    vColor = aColor.a > 0.0 ? aColor : EdgeColor;
    if (EdgeColors == 2)
    {
        vec3 way = abs(normalize(along));
        vColor = way.x > 0.99999 ? vec4(0.84, 0.16, 0.16, 1.0) : way.y > 0.99999 ? vec4(0.12, 0.59, 0.2, 1.0) : way.z > 0.99999 ? vec4(0.16, 0.31, 0.86, 1.0) : EdgeColor;
    }
    vAlong = vec3(atEnd ? reach : 0.0, 1.0, reach) * p.w;
    vDashed = aInfo.w < 0.0 ? (kind < 0.0 ? 2.0 : 1.0) : 0.0;
}
)",
                head(es) + COMMON + R"(
in vec3 vPosition;
in vec4 vColor;
in vec3 vAlong;
flat in float vDashed;
out vec4 oColor;
uniform float Fade;
uniform float DashLength;
uniform float Stub;
void main()
{
    if (isCut(vPosition)) discard;
    if (Stub > 0.0 && min(vAlong.x, vAlong.z - vAlong.x) / vAlong.y > Stub) discard;
    if (vDashed > 1.5) { if (mod(vAlong.x / vAlong.y, DashLength * 0.72) > DashLength * 0.3) discard; }
    else if (vDashed > 0.5 && mod(vAlong.x / vAlong.y, DashLength) > DashLength * 0.55) discard;
    oColor = vec4(veiled(faded(fogged(vColor.rgb, vPosition), vPosition, Fade), vPosition), vColor.a);
}
)"};
    }

    Program depth(bool es)
    {
        return {head(es) + R"(
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aFlat;
layout(location = 3) in vec4 aPlace;
layout(location = 4) in vec2 aDepth;
uniform mat4 ToEye;
uniform mat4 ToShadow;
out vec3 vPosition;
out float vDepth;
void main()
{
    vec4 p = ToEye * vec4(aPosition, 1.0);
    vPosition = p.xyz;
    gl_Position = ToShadow * p;
    vDepth = gl_Position.z;
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
}
)",
                head(es) + COMMON + R"(
in vec3 vPosition;
in float vDepth;
out vec4 oColor;
void main()
{
    if (isCut(vPosition)) discard;
    // Three bytes hold the depth; four would need an alpha that nothing blends.
    vec3 parts = fract(clamp(vDepth, 0.0, 0.99999) * vec3(1.0, 255.0, 65025.0));
    parts -= vec3(parts.yz / 255.0, 0.0);
    oColor = vec4(parts, 1.0);
}
)"};
    }

    Program flat(bool es)
    {
        return {head(es) + R"(
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec4 aColor;
uniform mat4 ToEye;
uniform mat4 ToClip;
uniform float Pull;
out vec3 vPosition;
out vec4 vColor;
void main()
{
    vec4 p = ToEye * vec4(aPosition, 1.0);
    vPosition = p.xyz;
    vColor = aColor;
    gl_Position = ToClip * p;
    gl_Position.z = max(gl_Position.z - Pull * gl_Position.w, 0.0);
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
}
)",
                head(es) + COMMON + R"(
in vec3 vPosition;
in vec4 vColor;
out vec4 oColor;
uniform int Dotted;
uniform float DotSize;
void main()
{
    if (isCut(vPosition)) discard;
    if (Dotted == 1)
    {
        vec2 cell = floor(gl_FragCoord.xy / DotSize);
        // Each second row stands between the dots of the one before.
        if (mod(cell.y, 4.0) > 0.5 || mod(cell.x + 2.0 * mod(floor(cell.y / 4.0), 2.0), 4.0) > 0.5) discard;
    }
    oColor = vColor;
}
)"};
    }

    Program sky(bool es)
    {
        return {head(es) + R"(
layout(location = 0) in vec2 aPosition;
layout(location = 1) in vec3 aRay;
out vec3 vRay;
void main()
{
    vRay = aRay;
    gl_Position = vec4(aPosition, 0.999, 1.0);
}
)",
                head(es) + R"(
in vec3 vRay;
out vec4 oColor;
uniform vec4 Background;
uniform vec4 Sky;
uniform vec4 Ground;
uniform int ShowSky;
uniform float SkyTop; // how far up the picture goes, one unit ahead
uniform int ShowGround; // 1: from above, -1: from below
void main()
{
    float up = vRay.z;
    vec3 color = Background.rgb;
    vec3 horizon = mix(Sky.rgb, vec3(1.0), 0.75);
    if (up >= 0.0 && ShowSky == 1) color = mix(horizon, Sky.rgb, clamp(up / SkyTop, 0.0, 1.0));
    if (up * float(ShowGround) < 0.0) color = mix(color, Ground.rgb, Ground.a);
    oColor = vec4(color, 1.0);
}
)"};
    }

    Program sheet(bool es)
    {
        return {head(es) + R"(
layout(location = 0) in vec2 aPosition;
layout(location = 1) in vec3 aRay;
out vec2 vPlace;
void main()
{
    vPlace = aRay.xy;
    gl_Position = vec4(aPosition, 0.0, 1.0);
}
)",
                head(es) + R"(
in vec2 vPlace;
out vec4 oColor;
uniform sampler2D Map;
uniform float Opacity;
void main()
{
    vec4 color = texture(Map, vPlace);
    oColor = vec4(color.rgb, color.a * Opacity);
}
)"};
    }
}
