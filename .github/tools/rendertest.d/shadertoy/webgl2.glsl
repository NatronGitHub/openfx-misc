// Language: WebGL 2
// iChannel0: Checker, filter=mipmap, wrap=repeat
// What GLSL ES 3.00 adds to GLSL ES 1.00: green if every check passes, else the number of the first check that fails,
// divided by 100, in red. iChannel0 is a checkerboard of 8-pixel squares; the values come from uniforms, so that
// the compiler does not fold them.
precision mediump sampler2D; // (GLSL ES only, where the sampler types are allowed)
struct Light { vec3 color; float power; };
const int table[4] = int[](1, 2, 4, 8);

int fail = 0;
void check(int n, bool ok) { if (!ok && fail == 0) { fail = n; } }
bool near(float a, float b, float eps) { return abs(a - b) <= eps; }

int chosen(int i)
{
    switch (i) {
    case 0:
        return 10;
    case 1:
    case 2:
        i += 20;
        break;
    default:
        i = -1;
    }
    return i;
}

void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    int zero = iFrame; // frame 0
    float fzero = float(zero);
    ivec2 pixel = ivec2(fragCoord);
    // integers
    uint h = uint(pixel.x + 1) * 2654435761u;
    check(1, (h ^ h) == 0u && (h >> 31) <= 1u && (~h + h) == 0xffffffffu);
    check(2, (pixel.x / 7) * 7 + pixel.x % 7 == pixel.x);
    check(3, (1 << (3 + zero)) == 8 && (0xf0 & 0x3c) == 0x30 && -5 / 2 == -2);
    check(4, chosen(zero) == 10 && chosen(zero + 2) == 22 && chosen(zero + 5) == -1);
    int sum = 0;
    for (int i = 0; i < table.length(); ++i) { sum += table[(i + zero) % 4]; }
    check(5, sum == 15);
    check(6, uvec3(1u, 2u, 3u).zyx == uvec3(3u, 2u, 1u) && uint(3.7 + fzero) == 3u);
    // bits of floating-point numbers, and packing
    check(7, floatBitsToUint(1. + fzero) == 0x3f800000u && uintBitsToFloat(0x40490fdbu + uint(zero)) > 3.14159);
    check(8, packHalf2x16(vec2(1., -2.) + fzero) == 0xc0003c00u);
    check(9, unpackHalf2x16(0x3555b800u + uint(zero)) == vec2(-0.5, 0.333251953125));
    check(10, packHalf2x16(vec2(65504., 6.103515625e-05) + fzero) == 0x04007bffu);
    check(11, packHalf2x16(vec2(5.9604644775390625e-08, 1e6) + fzero) == 0x7c000001u);
    check(12, packHalf2x16(vec2(1.00048828125, 1.00146484375) + fzero) == 0x3c023c00u); // ties to even
    check(13, packUnorm2x16(vec2(1., 0.5) + fzero) == 0x8000ffffu && unpackUnorm2x16(0xffffu + uint(zero)) == vec2(1., 0.));
    check(14, packSnorm2x16(vec2(-1., 1.) + fzero) == 0x7fff8001u && unpackSnorm2x16(0x7fff8001u + uint(zero)) == vec2(-1., 1.));
    // functions
    check(15, round(2.6 + fzero) == 3. && trunc(-2.6 + fzero) == -2. && roundEven(2.5 + fzero) == 2.);
    check(16, isnan(uintBitsToFloat(0x7fc00000u + uint(zero))) && isinf(1. / fzero));
    check(17, near(tanh(0.5 + fzero), 0.46211716, 1e-5) && near(asinh(1. + fzero), 0.88137359, 1e-5));
    mat2 m = mat2(2. + fzero, 1., 0., 4.);
    mat2 identity = m * inverse(m);
    check(18, near(determinant(m), 8., 1e-4) && near(identity[0][0], 1., 1e-5) && near(identity[1][0], 0., 1e-5));
    check(19, transpose(m)[0] == vec2(2., 0.) && mat3x2(1., 2., 3., 4., 5., 6.)[2] == vec2(5., 6.));
    Light light = Light(vec3(1., 2., 3.), 2.);
    Light[2] lights = Light[2](light, light);
    check(20, (lights[1].color * lights[0].power).z == 6.);
    // derivatives
    float d = 3. * fragCoord.x - 2. * fragCoord.y;
    check(21, near(dFdx(d), 3., 1e-3) && near(dFdy(d), -2., 1e-3) && near(fwidth(d), 5., 1e-3));
    // textures
    ivec2 size = textureSize(iChannel0, 0);
    vec2 uv = (vec2(pixel) + 0.5) / vec2(size);
    vec4 texel = texelFetch(iChannel0, pixel, 0);
    check(22, vec2(size) == iChannelResolution[0].xy);
    check(23, all(lessThan(abs(textureLod(iChannel0, uv, 0.) - texel), vec4(1e-3))));
    check(24, all(lessThan(abs(textureGrad(iChannel0, uv, vec2(0.), vec2(0.)) - texel), vec4(1e-3))));
    check(25, all(lessThan(abs(textureLodOffset(iChannel0, uv, 0., ivec2(1, 0)) - textureLod(iChannel0, uv + vec2(1. / float(size.x), 0.), 0.)), vec4(1e-3))));
    vec4 mean = textureLod(iChannel0, vec2(0.5), 20.);
    check(26, textureSize(iChannel0, 1).x == size.x / 2 && near(mean.r, 0.5, 0.1));
    check(27, all(lessThan(abs(texture(iChannel0, uv + 3.) - texture(iChannel0, uv)), vec4(1e-2))));
    fragColor = (fail == 0) ? vec4(0., 1., 0., 1.) : vec4(float(fail) / 100., 0., 0., 1.);
}
