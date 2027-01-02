// Buffers in WebGL 1: the left half of Buffer A is 0, the right one 4, and Buffer C reads about 2 in its mipmaps. Image
// is green
// Tab: Buffer A
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = vec4((fragCoord.x < iResolution.x / 2.) ? 0. : 4., iFrame, 0., 1.);
}
// Tab: Buffer C
// iChannel3: Buffer A, filter=mipmap
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = texture2D(iChannel3, fragCoord / iResolution.xy, 20.);
}
// Tab: Image
// iChannel0: Buffer C
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    vec4 mean = texture2D(iChannel0, fragCoord / iResolution.xy);
    fragColor = (abs(mean.r - 2.) < 0.5 && abs(mean.g - 3.) < 0.001) ? vec4(0., 1., 0., 1.) : mean / 100.;
}
