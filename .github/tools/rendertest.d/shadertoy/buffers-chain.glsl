// Language: WebGL 2
// Each buffer reads the one before, and Image, which is green, checks the result. iChannel0 of Image is the input of the
// node, whose corner may be anywhere.
// Tab: Common
#define AT(n, p) texelFetch(iChannel##n, ivec2(p), 0) // (which channel a macro reads can't be seen in the source)
//iChannel1: Buffer A
// Tab: Buffer A
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    if (fragCoord.x < 4.) {
        discard; // these pixels are 0
    }
    fragColor = vec4(fragCoord, 1., 1.);
}
// Tab: Buffer B
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = AT(1, fragCoord) * 2.;
}
// Tab: Buffer C
//iChannel1:Buffer B
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    if (fragCoord.y < 4.) {
        discard;
    }
    fragColor = AT(1, fragCoord) + vec4(0., 0., 3., 0.);
}
// Tab: Buffer D
// iChannel1: Buffer C, filter=mipmap
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = AT(1, fragCoord).bgra;
    // blue is the same in the mipmap level 1 of Buffer C, whose texture was that of Buffer A
    fragColor.r = texelFetch(iChannel1, ivec2(fragCoord) / 2, 1).b;
}
// Tab: Image
// BBox: iChannel0
// iChannel1: Buffer D
// iChannel2: Buffer B
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    vec4 expected = (fragCoord.y < 4.) ? vec4(0.) : (fragCoord.x < 4.) ? vec4(3., 0., 0., 0.) : vec4(5., 2. * fragCoord.y, 2. * fragCoord.x, 2.);
    int failed = 0;
#define CHECK(n, test) if (failed == 0 && !(test)) { failed = n; }
    CHECK(1, all(lessThan(abs(AT(1, fragCoord) - expected), vec4(1e-3))))
    // the corner of the input of the node, then those of the buffers from it: they are the output's
    CHECK(2, iChannelOffset[0] == vec2(8., 8.))
    CHECK(3, iChannelOffset[1] == vec2(0.) && iChannelOffset[2] == vec2(0.))
    // the size of a buffer whose image isn't read here
    CHECK(4, iChannelResolution[2].xy == iResolution.xy)
    CHECK(5, textureSize(iChannel0, 0) == ivec2(iResolution.xy))
    fragColor = (failed == 0) ? vec4(0., 1., 0., 1.) : vec4(float(failed) / 100., 0., 0., 1.);
}
