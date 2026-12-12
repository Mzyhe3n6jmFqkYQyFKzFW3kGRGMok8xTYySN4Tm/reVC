// Coral's sky.
//
// The engine's sky - the cleared gradient, the horizon pass and the cloud
// sprites - is not drawn when Coral owns the frame. This pass is the sky
// instead: a vertical gradient from the hour's own top and bottom colours, a
// horizon that meets the world's fog, a sun disc and glow at the exact
// direction the world is lit from, drifting clouds and stars at night.
//
// Everything here is drawn in the same linear space and through the same
// exposure as the ground, which is what keeps the sky and the street in
// agreement at 22:00 and at noon.
//
//   c0  sun direction (xyz: towards the sun)
//   c1  sun core rgb, w: its size from the timecycle
//   c2  zenith colour, c3 horizon colour, c4 the fog
//   c5  camera right, c6 up, c7 at  (the axes the world is drawn with)
//   c8  view window x, y, indoor flag, unused
//   c9  daylight, cloud cover, seconds, unused
//   c10 exposure, HDR target, unused, unused
float4 sunDir : register(c0);
float4 sunCore : register(c1);
float4 sunCorona : register(c11);
float4 skyTop : register(c2);
float4 skyHorizon : register(c3);
float4 fogColour : register(c4);
float4 camRight : register(c5);
float4 camUp : register(c6);
float4 camAt : register(c7);
float4 viewWindow : register(c8);
float4 skyParams : register(c9);
float4 misc : register(c10);

#define daylight	(skyParams.x)
#define cloudCover	(skyParams.y)
#define skyTime		(skyParams.z)
#define indoor		(viewWindow.z)
#define ldrExposure	(misc.x)
#define hdrTarget	(misc.y)

float3 ToSrgb(float3 c)
{
	return pow(max(c, 0.0), 1.0/2.2);
}

float Hash(float2 p)
{
	return frac(sin(dot(p, float2(127.1, 311.7)))*43758.5453);
}

float Noise(float2 p)
{
	float2 i = floor(p);
	float2 f = frac(p);
	float2 u = f*f*(3.0 - 2.0*f);
	return lerp(lerp(Hash(i), Hash(i + float2(1.0, 0.0)), u.x),
	            lerp(Hash(i + float2(0.0, 1.0)),
	                 Hash(i + float2(1.0, 1.0)), u.x), u.y);
}

float Fbm(float2 p)
{
	float sum = 0.0;
	float amp = 0.5;
	[unroll] for(int i = 0; i < 5; i++){
		sum += amp*Noise(p);
		p = p*2.03 + float2(11.3, 7.1);
		amp *= 0.5;
	}
	return sum;
}

float4 main(float4 pos : POSITION, float2 ndc : TEXCOORD0) : COLOR
{
	// The direction this pixel looks in, built from the camera's own axes and
	// the view window the projection was made with.
	// The camera frame's at axis points away from the view, so the direction
	// this pixel looks in is minus it - the same axis the world is projected
	// with, read the other way.
	float3 dir = camRight.xyz*(ndc.x*viewWindow.x) +
	             camUp.xyz*(ndc.y*viewWindow.y) -
	             camAt.xyz;
	dir = normalize(dir);

	// An interior is not under the sky; it gets the hour's fog and nothing else,
	// which is the same "no light, no brightness" rule the rooms follow.
	if(indoor > 0.5)
		return float4(ToSrgb(fogColour.rgb), 1.0);

	// This world is Z-up: elevation is the z component of the view direction,
	// not y. Everything below - the gradient, the sun, the clouds, the stars -
	// is in that basis.
	float h = dir.z;
	float up = saturate(h);

	// The gradient: the horizon colour at the horizon, the zenith colour above,
	// with a sharper curve near the horizon so it reads as sky and not a ramp.
	// The hour gives two colours that are often close; drawing them as a real sky
	// means the horizon is the pale haze the fog is made of and the zenith is the
	// top colour deepened, so the gradient is visible without inventing a palette.
	// Three stops, not two: a pale haze band sitting on the fog at the
	// horizon, the hour's bottom colour under it, and the top colour deepened
	// at the zenith. The haze is what makes the sky meet the ground instead of
	// ending in a saturated line.
	float3 haze = lerp(fogColour.rgb, float3(1.0, 0.98, 0.94), 0.40*saturate(daylight));
	float3 horizon = lerp(skyHorizon.rgb, haze, 0.35);
	float3 zenith = skyTop.rgb*0.55;
	float3 sky = lerp(horizon, zenith, pow(up, 0.75));

	// A warm band at the horizon on the sun's side: the last of the daylight
	// catching the haze, which is the orange a player remembers at dusk.
	float3 flatDir = normalize(float3(dir.x, dir.y, 0.0001));
	float3 flatSun = normalize(float3(sunDir.x, sunDir.y, 0.0001));
	float towardsSun = saturate(dot(flatDir, flatSun)*0.5 + 0.5);
	/*
	 * How much of the warmth there is. This is the *low* sun - strongest when
	 * the sun is on the horizon and gone once there is daylight in the sky - and
	 * it was the other way round: saturate(sunDir.z*6) is one at noon, so the
	 * whole cloud layer was lit by the sun's own core colour (an orange) at full
	 * strength in the middle of the day, which is a salmon sky with red above
	 * one. At night there is no daylight, so there is no band either.
	 */
	float lowSun = saturate(1.0 - sunDir.z*4.0)*saturate(daylight*3.0);
	sky += sunCorona.rgb*pow(towardsSun, 6.0)*exp(-abs(h)*5.0)*0.30*lowSun;

	// The sun: a disc at the light's own direction, with a glow around it. The
	// size is the timecycle's, so a mod that changes it changes the sky - but it
	// is held to a physical range. The value is authored per weather row, and a
	// row that carries a large one (the sunset size, a haze row) multiplied by
	// 0.013 gave the *disc* a radius of a radian: a dome of the sun's colour over
	// half the sky, with the blue left only in the far corners. No sun is wider
	// than a few degrees, and a weather row cannot make one.
	float cosSun = dot(dir, sunDir.xyz);
	float visSun = saturate(sunDir.z*25.0 + 0.9);
	float radius = clamp(sunCore.w*0.013, 0.004, 0.06);
	float disc = smoothstep(cos(radius*1.25), cos(radius*0.8), cosSun)*visSun;
	float glow = pow(saturate(cosSun), 300.0)*0.55 +
	             pow(saturate(cosSun), 28.0)*0.07;
	// The disc and the forward scatter around it are white while the sun is up,
	// and take the timecycle's corona colour as it goes down. That colour is
	// authored for dusk - (1.000 0.216 0.000) at this hour - so applying it to a
	// noon sun painted the sky the colour of a sunset. The horizon band below
	// keeps the corona colour, because that is where the low sun lives.
	float3 sunTint = lerp(sunCorona.rgb, float3(1.0, 1.0, 1.0),
	                      saturate(sunDir.z*3.0));
	sky += sunTint*disc*2.5 + sunTint*glow*visSun;

	// Clouds: a moving noise layer on a plane overhead, lit by the same sun -
	// grey by day, warm at dusk, almost black at night. They fade out at the
	// horizon so the skyline stays crisp.
	// Stereographic, so the layer does not collapse to a point overhead.
	float2 cloudUV = dir.xy/(1.0 + max(h, 0.0))*2.2;
	cloudUV += float2(skyTime*0.006, skyTime*0.0025);
	float f = Fbm(cloudUV*1.3);
	float cover = saturate((f - (1.0 - cloudCover))*2.2);
	cover *= smoothstep(0.015, 0.16, h);
	float3 cloudLit = lerp(float3(0.02, 0.025, 0.035),
	                       lerp(fogColour.rgb, float3(1.0, 1.0, 1.0), 0.55)*1.15,
	                       saturate(daylight));
	cloudLit = lerp(cloudLit, sunCorona.rgb*1.4, lowSun*0.55);
	cloudLit *= 0.75 + 0.35*saturate(sunDir.z);
	sky = lerp(sky, cloudLit, cover*0.9);

	// Stars: a sparse hash field that only exists once the sun is down.
	float star = step(0.9975, Hash(floor(dir.xy*420.0 + dir.z*13.0)));
	sky += star*(1.0 - saturate(daylight*3.0))*0.7;

	// The horizon has to meet the ground: the lowest part of the sky is the fog
	// the world fades into, so there is no seam where the two touch.
	float horizonFade = saturate(1.0 - abs(h)*16.0);
	sky = lerp(sky, fogColour.rgb, horizonFade*0.7);

	if(hdrTarget > 0.5)
		return float4(sky*ldrExposure, 1.0);
	return float4(ToSrgb(min(sky, float3(1.0, 1.0, 1.0))), 1.0);
}
