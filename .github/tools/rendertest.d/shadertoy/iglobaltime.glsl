// a WebGL 1 shader: in WebGL 2, the message names the language that it needs
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = vec4(iGlobalTime);
}
