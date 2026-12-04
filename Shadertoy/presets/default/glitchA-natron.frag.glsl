// https://www.shadertoy.com/view/MscGzl

// Click to set the glitch boundary.

// iChannel0: Source, filter=linear, wrap=clamp
// BBox: iChannel0

uniform float GlitchAmount = 1.0; // Intensity, min=0., max=1.

vec4 posterize(vec4 color, float numColors)
{
    return floor(color * numColors + 0.5) / numColors;
}

vec2 quantize(vec2 v, float steps)
{
    // 0 steps (t = 0, e.g. at integer times) would give 0/0: use the limit, 0, for v in [0,1)
    return steps > 0.0 ? floor(v * steps) / steps : vec2(0.0);
}

float dist(vec2 a, vec2 b)
{
    return distance(a, b); // (pow() of a negative base is undefined)
}

void mainImage( out vec4 fragColor, in vec2 fragCoord )
{   
	vec2 uv = fragCoord.xy / iResolution.xy;
    float amount = pow(GlitchAmount, 2.0);
    vec2 pixel = iRenderScale.xy / iResolution.xy;    
    vec4 color = texture2D(iChannel0, uv);
    // (mod by 0, at Intensity 0 or sqrt(0.5), is undefined: t is 0 there)
    float period = amount * 100.0 * (amount - 0.5);
    float t = period != 0.0 ? mod(mod(iTime, period) * 109.0, 1.0) : 0.0;
    vec4 postColor = posterize(color, 16.0);
    vec4 a = posterize(texture2D(iChannel0, quantize(uv, 64.0 * t) + pixel * (postColor.rb - vec2(.5)) * 100.0), 5.0).rbga;
    vec4 b = posterize(texture2D(iChannel0, quantize(uv, 32.0 - t) + pixel * (postColor.rg - vec2(.5)) * 1000.0), 4.0).gbra;
    vec4 c = posterize(texture2D(iChannel0, quantize(uv, 16.0 + t) + pixel * (postColor.rg - vec2(.5)) * 20.0), 16.0).bgra;
    fragColor = mix(
        			texture2D(iChannel0, 
                              uv + amount * (quantize((a * t - b + c - (t + t / 2.0) / 10.0).rg, 16.0) - vec2(.5)) * pixel * 100.0),
                    (a + b + c) / 3.0,
                    (0.5 - (dot(color, postColor) - 1.5)) * amount);
}
