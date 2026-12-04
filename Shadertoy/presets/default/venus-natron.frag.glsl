// https://www.shadertoy.com/view/llsGWM

// Style variation of : https://www.shadertoy.com/view/ltXGD7

// iChannel0: Rand (The output of a Rand plugin with Static Seed checked, or tex16.png), filter=mipmap, wrap=repeat

#define X c += mix(texture2D(iChannel0, vec2(.5), 20.), texture2D(iChannel0, p*.1 - t*.002), inside); p *= .4; c *= .7;

void mainImage( out vec4 f, in vec2 w ) {
	vec2 p = iResolution.xy;
	float d = length(p = (w.xy*2.-p) / p.y), t = iTime;
    vec4 b = vec4(.8,.4,.2,1)+p.y, c = b+b;
    // asin is undefined (NaN) outside the disk (d > 1), and 0/0 at its center: clamp d, and
    // outside the disk use the texture's average (its coarsest mipmap level) for the glow
    float inside = step(d, 1.);
    p = p * asin(min(d, 1.)) / max(d, 1e-6) + 5.;
    p = p * p.y + t;
    X X X X X
	f = (c.g+(b-c.g)*c.r) * (1.5-d*d);
}

