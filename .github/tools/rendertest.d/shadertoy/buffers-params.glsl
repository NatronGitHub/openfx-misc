// Language: WebGL 2
// The parameters of several tabs: their default values give (0.25, 0.5, 0.75, 1)
// Tab: Common
uniform float amount = 0.25; // Amount (Used by both tabs.), min=0., max=2.
// Tab: Buffer B
// iChannel2: iChannel1, filter=mipmap, wrap=mirror
// iChannel1: iChannel3 (A mask.)
uniform float green = 0.5; // Green
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = vec4(amount, green, texture(iChannel2, vec2(0.5)).r, texture(iChannel1, vec2(0.5)).a);
}
// Tab: Image
// iChannel0: Buffer B
uniform float blue = 0.75; // Blue
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = texture(iChannel0, vec2(0.5)) + vec4(amount - 0.25, 0., blue - 1., 0.);
}
