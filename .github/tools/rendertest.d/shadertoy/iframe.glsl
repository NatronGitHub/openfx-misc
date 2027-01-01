// iFrame is the frame number
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    fragColor = vec4(float(iFrame) / 10., float(iFrame) / 20., float(iFrame) / 40., 1.);
}
