// Language: WebGL 2
// Tab: Buffer A
// iChannel1: Buffer B
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = texture(iChannel1, vec2(0.5)) + 1.;
}
// Tab: Buffer B
// iChannel0: Buffer A
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = texture(iChannel0, vec2(0.5));
}
// Tab: Image
// iChannel0: Buffer B
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = texture(iChannel0, vec2(0.5));
}
