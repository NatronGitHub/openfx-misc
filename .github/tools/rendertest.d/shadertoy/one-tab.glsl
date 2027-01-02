// Language: WebGL 2
// No tab: the Buffer A of the file before is emptied, and this name is the label of the input of the node
// iChannel0: Buffer A
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = texture(iChannel0, fragCoord / iResolution.xy);
}
