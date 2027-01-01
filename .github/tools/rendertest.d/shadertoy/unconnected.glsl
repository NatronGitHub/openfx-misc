// iChannel1 to iChannel3, which are not connected, are black and opaque; iChannel0 is connected
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    vec2 uv = fragCoord / iResolution.xy;
    vec4 none = max(max(texture2D(iChannel1, uv), texture2D(iChannel2, uv)), texture2D(iChannel3, uv));
    fragColor = vec4(texture2D(iChannel0, uv).r, none.r, none.g + none.b, none.a);
}
