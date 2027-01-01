// for an Alpha input and an Alpha output: half the alpha of iChannel0 (1 if its colour is not black)
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    vec4 c = texture2D(iChannel0, fragCoord / iResolution.xy);
    fragColor = vec4(0.1, 0.2, 0.3, c.rgb == vec3(0.) ? 0.5 * c.a : 1.);
}
