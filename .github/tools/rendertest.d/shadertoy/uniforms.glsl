// The uniforms at frame 50 (2 s at 25 frames per second), scale 0.5, for the parameters given in Shadertoy.sh: green if
// they have the expected values, else the number of the first check that fails, divided by 100, in red. In both languages
int fail = 0;
void check(int n, bool ok) { if (!ok && fail == 0) { fail = n; } }
bool near(float a, float b) { return abs(a - b) <= 1e-4 * max(1., abs(b)); }
bool near(vec2 a, vec2 b) { return near(a.x, b.x) && near(a.y, b.y); }

void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    check(1, near(iResolution.xy, vec2(360., 288.)) && iResolution.z == 1.);
    check(2, near(iTime, 2.));
    check(3, near(iTimeDelta, 0.04));
    check(4, iFrame == 50);
    check(5, near(iChannelTime[0], 2.) && near(iChannelTime[3], 2.));
    check(6, near(iChannelResolution[0].xy, vec2(360., 288.)) && iChannelResolution[1].xy == vec2(0.));
    // the mouse is pressed at canonical (20,40), then is at (100,200)
    check(7, near(iMouse.xy, vec2(50., 100.)) && near(iMouse.zw, vec2(10., 20.)));
    check(8, near(iDate.x, 2026.) && near(iDate.y, 11.) && near(iDate.z, 31.) && near(iDate.w, 1002.));
    check(9, iSampleRate == 44100.);
    check(10, near(iRenderScale, vec2(0.5)));
    check(11, iChannelOffset[0] == vec2(0.) && iChannelOffset[1] == vec2(0.));
    check(12, fragCoord.x > 0. && fragCoord.x < 360. && fragCoord.y > 0. && fragCoord.y < 288. && fract(fragCoord) == vec2(0.5));
#if __VERSION__ >= 300
    check(13, near(iFrameRate, 25.));
    check(14, HW_PERFORMANCE == 1);
#endif
    if (fail == 0) {
        fragColor = vec4(0., 1., 0., 1.);
    } else {
        fragColor = vec4(float(fail) / 100., 0., 0., 1.);
    }
}
