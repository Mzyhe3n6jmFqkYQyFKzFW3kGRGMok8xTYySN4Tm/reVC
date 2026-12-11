// Coral's sky, the GL side of coralSky_PS.hlsl: a gradient from the hour's top
// and bottom colours, a horizon that meets the world's fog, a sun disc and glow
// at the direction the world is lit from, drifting clouds and stars at night.
// Drawn in the same linear space and through the same exposure as the ground.
uniform vec4 u_sunDir;
uniform vec4 u_sunCore;		// rgb: the disc's colour, w: its size
uniform vec4 u_sunCorona;	// rgb: the glow's colour
uniform vec4 u_skyTop;
uniform vec4 u_skyHorizon;
uniform vec4 u_fogColour;
uniform vec4 u_camRight;
uniform vec4 u_camUp;
uniform vec4 u_camAt;
uniform vec4 u_viewWindow;	// x, y: half extents at z=1; z: indoor
uniform vec4 u_skyParams;	// x daylight, y cloud cover, z seconds
uniform vec4 u_skyMisc;		// x exposure, y HDR target

in vec2 v_ndc;
out vec4 fragColor;

#define daylight	(u_skyParams.x)
#define cloudCover	(u_skyParams.y)
#define skyTime		(u_skyParams.z)
#define indoor		(u_viewWindow.z)
#define ldrExposure	(u_skyMisc.x)
#define hdrTarget	(u_skyMisc.y)

vec3
ToSrgb(vec3 c)
{
	return pow(max(c, vec3(0.0)), vec3(1.0/2.2));
}

float
Hash(vec2 p)
{
	return fract(sin(dot(p, vec2(127.1, 311.7)))*43758.5453);
}

float
Noise(vec2 p)
{
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 u = f*f*(3.0 - 2.0*f);
	return mix(mix(Hash(i), Hash(i + vec2(1.0, 0.0)), u.x),
	           mix(Hash(i + vec2(0.0, 1.0)), Hash(i + vec2(1.0, 1.0)), u.x), u.y);
}

float
Fbm(vec2 p)
{
	float sum = 0.0;
	float amp = 0.5;
	for(int i = 0; i < 5; i++){
		sum += amp*Noise(p);
		p = p*2.03 + vec2(11.3, 7.1);
		amp *= 0.5;
	}
	return sum;
}

void
main(void)
{
	vec3 dir = u_camRight.xyz*(v_ndc.x*u_viewWindow.x) +
	           u_camUp.xyz*(v_ndc.y*u_viewWindow.y) -
	           u_camAt.xyz;
	dir = normalize(dir);

	if(indoor > 0.5){
		fragColor = vec4(ToSrgb(u_fogColour.rgb), 1.0);
		return;
	}

	// Z-up world: elevation is z.
	float h = dir.z;
	float up = clamp(h, 0.0, 1.0);

	vec3 haze = mix(u_fogColour.rgb, vec3(1.0, 0.98, 0.94), 0.40*clamp(daylight, 0.0, 1.0));
	vec3 horizon = mix(u_skyHorizon.rgb, haze, 0.35);
	vec3 zenith = u_skyTop.rgb*0.55;
	vec3 sky = mix(horizon, zenith, pow(up, 0.8));

	vec3 flatDir = normalize(vec3(dir.x, dir.y, 0.0001));
	vec3 flatSun = normalize(vec3(u_sunDir.x, u_sunDir.y, 0.0001));
	float towardsSun = clamp(dot(flatDir, flatSun)*0.5 + 0.5, 0.0, 1.0);
	float lowSun = clamp(u_sunDir.z*6.0, 0.0, 1.0);
	sky += u_sunCorona.rgb*pow(towardsSun, 6.0)*exp(-abs(h)*5.0)*0.30*lowSun;

	float cosSun = dot(dir, u_sunDir.xyz);
	float visSun = clamp(u_sunDir.z*25.0 + 0.9, 0.0, 1.0);
	float radius = max(0.04, u_sunCore.w*0.013);
	float disc = smoothstep(cos(radius*1.25), cos(radius*0.8), cosSun)*visSun;
	float glow = pow(max(cosSun, 0.0), 300.0)*0.55 +
	             pow(max(cosSun, 0.0), 28.0)*0.07;
	sky += u_sunCore.rgb*disc*2.5 + u_sunCorona.rgb*glow*visSun;

	vec2 cloudUV = dir.xy/(1.0 + max(h, 0.0))*2.2;
	cloudUV += vec2(skyTime*0.006, skyTime*0.0025);
	float f = Fbm(cloudUV*1.3);
	float cover = clamp((f - (1.0 - cloudCover))*3.0, 0.0, 1.0);
	cover *= smoothstep(0.015, 0.16, h);
	vec3 cloudLit = mix(vec3(0.02, 0.025, 0.035),
	                    mix(u_fogColour.rgb, vec3(1.0), 0.55)*1.15,
	                    clamp(daylight, 0.0, 1.0));
	cloudLit = mix(cloudLit, u_sunCorona.rgb*1.4,
	                lowSun*0.55*clamp(daylight*2.0, 0.0, 1.0));
	cloudLit *= 0.75 + 0.35*clamp(u_sunDir.z, 0.0, 1.0);
	sky = mix(sky, cloudLit, cover*0.9);

	float star = step(0.9975, Hash(floor(dir.xy*420.0 + dir.z*13.0)));
	sky += star*(1.0 - clamp(daylight*3.0, 0.0, 1.0))*0.7;

	float horizonFade = clamp(1.0 - abs(h)*16.0, 0.0, 1.0);
	sky = mix(sky, u_fogColour.rgb, horizonFade*0.7);

	if(hdrTarget > 0.5)
		fragColor = vec4(sky*ldrExposure, 1.0);
	else
		fragColor = vec4(ToSrgb(min(sky, vec3(1.0))), 1.0);
}
