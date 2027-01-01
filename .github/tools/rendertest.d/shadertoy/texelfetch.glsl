// a WebGL 2 shader, without the comment that says so: in WebGL 1, the message names the language that it needs
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = texelFetch(iChannel0, ivec2(fragCoord), 0);
}
