// Language: WebGL 2
// Tab: Common
float one() { return 1.; }
// Tab: Buffer C
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = vec4(one());
    fragColor.r = undeclaredVariable; // line 4 of the tab
}
// Tab: Image
// iChannel0: Buffer C
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = texture(iChannel0, vec2(0.5));
}
