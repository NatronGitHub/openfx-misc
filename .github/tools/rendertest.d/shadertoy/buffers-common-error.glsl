// Language: WebGL 2
float one()
{
    return undeclaredVariable; // line 4 of Common, since the text before the first tab goes there
}
// Tab: Image
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = vec4(one());
}
