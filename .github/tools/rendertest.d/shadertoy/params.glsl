// Language: WebGL 2
// iChannel0: Front (The front image.), filter=nearest, wrap=clamp
// BBox: iChannel0
// The parameters made from the uniforms: their default values give (0.25, 0.5, 0.75, 1)
uniform float amount = 0.25; // Amount (The red channel.), min=0., max=2.
uniform int count = 2; // Count (The number of quarters in the green channel.), min=1, max=7
uniform bool enabled = true; // Enabled
uniform vec2 offset = vec2(0.5, 0.25); // Offset (Their sum is the blue channel.)
uniform vec3 color = vec3(0.25, 0.25, 0.5); // Color
uniform vec4 weights = vec4(1., 0., 0., 0.); // Weights

void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    float one = texelFetch(iChannel0, ivec2(0), 0).r * (color.r + color.g + color.b) * weights.x;
    fragColor = vec4(amount, float(count) / 4., offset.x + offset.y, one);
    if (!enabled) {
        fragColor = vec4(0.);
    }
}
