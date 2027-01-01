// Language: WebGL 2
// The passes: each buffer holds values that the next one and Image check, beyond 0 to 1 and with an alpha. Image is
// green, or red at a hundredth of the number of the first check that fails.
// Tab: Common
const float kScale = 4.;
#define SIZE textureSize(iChannel0, 0)
vec4 pattern(vec2 p)
{
    return vec4(p * kScale, -1., 0.25);
}
// Tab: Buffer A
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = pattern(fragCoord);
}
// Tab: Buffer B
// iChannel0: Buffer A, filter=nearest
// iChannel1: iChannel2
// Twice Buffer A mirrored in x, with the blue of the node's third input
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    ivec2 p = ivec2(fragCoord);
    fragColor = 2. * texelFetch(iChannel0, ivec2(SIZE.x - 1 - p.x, p.y), 0);
    fragColor.b = texture(iChannel1, fragCoord / iResolution.xy).b;
}
// Tab: Buffer D
// Nothing reads it: it isn't rendered, so that it may read itself
// iChannel0: Buffer D
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = texelFetch(iChannel0, ivec2(fragCoord), 0) + 1.;
}
// Tab: Image
// iChannel0: Buffer B, filter=nearest
// iChannel1: Front (The first input of the node.), filter=nearest, wrap=clamp
// iChannel2: Buffer A
// iChannel3: Buffer C
// BBox: iChannel1
bool near4(vec4 a, vec4 b)
{
    return all(lessThan(abs(a - b), vec4(5e-3))); // (an input of the node may have 8 bits)
}
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    ivec2 p = ivec2(fragCoord);
    int failed = 0;
#define CHECK(n, test) if (failed == 0 && !(test)) { failed = n; }
    // the buffers have the size of the whole image
    CHECK(1, SIZE == ivec2(iResolution.xy))
    CHECK(2, iChannelResolution[0].xy == iResolution.xy)
    CHECK(3, iChannelResolution[2].xy == iResolution.xy)
    // Buffer A in Image: 32-bit floats, not clamped, with the alpha
    CHECK(4, near4(texelFetch(iChannel2, p, 0), pattern(fragCoord)))
    // Buffer B, from Buffer A and an input of the node
    vec4 b = 2. * pattern(vec2(iResolution.x - fragCoord.x, fragCoord.y));
    b.b = 0.75;
    CHECK(5, near4(texelFetch(iChannel0, p, 0), b))
    // the filter of a buffer is linear by default, and its wrap mode is clamp
    CHECK(6, near4(texture(iChannel2, vec2(8., 8.) / iResolution.xy), pattern(vec2(8.))))
    CHECK(7, near4(texture(iChannel2, vec2(-1.)), pattern(vec2(0.5))))
    // a buffer without a source is black
    CHECK(8, texture(iChannel3, vec2(0.5)) == vec4(0., 0., 0., 1.))
    CHECK(9, near4(texture(iChannel1, vec2(0.5)), vec4(0.5)))
    fragColor = (failed == 0) ? vec4(0., 1., 0., 1.) : vec4(float(failed) / 100., 0., 0., 1.);
}
