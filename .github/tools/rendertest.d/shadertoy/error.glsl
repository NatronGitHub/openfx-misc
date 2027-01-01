// the error is at line 7, in both languages
#define TWO_LINES(x) \
    ((x) + 1.)
void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    float a = TWO_LINES(iTime);
    a = undeclaredVariable;
    fragColor = vec4(a);
}
