// Coral's shading: one metallic/roughness model for the world and the objects,
// with the world's normal derived where Vice City never stored one.
//
// Brightness is the sum of the lights and nothing else. The sun is lit on the
// surface's normal - the vertex normal where the geometry has one, otherwise
// the triangle's own from the screen-space derivatives of the world position
// (dFdx/dFdy below), which gives Vice City's normal-less world a real
// per-triangle normal and lets the sun light a facade. The sky is an ambient
// light. The rest is the lights in data/lights.toml and the map's 2dfx lights.
// The vertex colour only tints the albedo: it is never exposure, and a surface
// no light reaches is black on purpose.
uniform sampler2D tex0;
uniform sampler2D tex1;
uniform sampler2D tex2;
// The material table's normal map. It lives on its own stage because the four
// librw names are taken (unit 3 is the sun shadow map).
uniform sampler2D tex4;
/*
 * The standard set's four scalar maps as one RGBA texture: R occlusion,
 * G roughness, B metalness, A height. One unit for all four is the point - the
 * four maps a free PBR material ships would otherwise cost four samplers.
 */
uniform sampler2D tex6;
// The emissive map, a colour and so not part of the packed one.
uniform sampler2D tex7;

uniform vec3 u_eye;
uniform vec4 u_matColor;
uniform vec4 u_coralMat;
uniform vec4 u_coralFlags;
uniform vec4 u_coralMisc;
// x: the material has a normal map, y: how far it bends the shading, z/w: how
// many times it repeats over the albedo's own uv. Uploaded for every material; a
// material without a map costs one comparison.
uniform vec4 u_coralNormal;
// The map's size in pixels, so a fragment can weigh a texel against a pixel.
uniform vec4 u_coralNormalSize;
// x: has a packed map, y: carries occlusion, z: roughness, w: metalness.
uniform vec4 u_coralMaps;
// x: has an emissive map, y: the occlusion dial, zw unused.
uniform vec4 u_coralMapsMisc;
// The emission contract, the same two records as the D3D9 side (c52/c53): x
// emissive, y strength, and the linear colour.
uniform vec4 u_emissiveParams;
uniform vec4 u_emissiveColor;
uniform vec4 u_sunDir;
uniform vec4 u_sunColor;
uniform vec4 u_skyTop;
uniform vec4 u_skyHorizon;
uniform vec4 u_ground;
uniform vec4 u_ambient;
// The frame's lights, four vec4 per light: position and 1/range^2, colour and
// intensity, direction and cos(outer cone), type and the cone's slope.
uniform vec4 u_lights[64];
uniform vec2 u_lightParams;

// The sun shadow map's uniforms and its 3x3 PCF come from CoralShadow, which
// owns the depth raster and the bias.
#define CORALSHADOW_GLSL
#include "coralShadow.inc"

FSIN vec3 v_world;
FSIN vec3 v_normal;
FSIN vec2 v_tex0;
FSIN vec2 v_tex1;
FSIN vec4 v_color;
FSIN float v_fog;

#define metalness  (u_coralMat.x)
#define roughness  (u_coralMat.y)
#define lightMapMul (u_coralMat.z)
#define glossMul   (u_coralMat.w)

#define hasGloss   (u_coralFlags.x)
#define hasLightMap (u_coralFlags.y)
#define surfAmbient (u_coralFlags.z)

#define ldrExposure (u_coralMisc.x)
#define hdrTarget  (u_coralMisc.y)
#define daylight   (u_coralMisc.z)
#define debugView  (u_coralMisc.w)

#define PI 3.14159265
#define CORAL_LIGHT_MAX 16
// How much of the baked vertex colour survives as a tint on the albedo.
#define TINT_AMOUNT 0.35
// How far below an object's own pixels its shadow is sampled.
#define OBJECT_LIFT 1.6

vec3
SrgbToLinear(vec3 c)
{
	return pow(max(c, vec3(0.0)), vec3(2.2));
}

vec3
LinearToSrgb(vec3 c)
{
	return pow(max(c, vec3(0.0)), vec3(1.0/2.2));
}

// Narkowicz's ACES fit divided by its own value at white, so a surface the game
// drew as white comes back white instead of grey.
vec3
ToneCurve(vec3 x)
{
	vec3 c = clamp((x*(2.51*x + 0.03))/(x*(2.43*x + 0.59) + 0.14), 0.0, 1.0);
	return c*(1.0/0.8035);
}

vec3
SkyRadiance(vec3 dir, float rough)
{
	float up = dir.y*0.5 + 0.5;
	vec3 sky = mix(u_skyHorizon.rgb, u_skyTop.rgb, up*up);
	vec3 blur = mix(u_skyHorizon.rgb, u_skyTop.rgb, 0.5);
	sky = mix(sky, blur, sqrt(rough));
	return mix(u_ground.rgb, sky, smoothstep(-0.25, 0.15, dir.y));
}

vec3
SkyIrradiance(vec3 n)
{
	float up = n.y*0.5 + 0.5;
	vec3 sky = mix(u_skyHorizon.rgb, u_skyTop.rgb, up*up);
	return mix(u_ground.rgb, sky, smoothstep(-0.2, 0.25, n.y));
}

// One light record. Type 0 is a point light, 1 a spot, 2 a directional.
vec3
CoralLights(vec3 N, vec3 worldPos, vec3 albedo)
{
	float count = u_lightParams.x;
	float gain = u_lightParams.y;
	vec3 sum = vec3(0.0);
	for(int i = 0; i < CORAL_LIGHT_MAX; i++){
		if(float(i) >= count)
			break;
		vec4 posRange = u_lights[i*4 + 0];
		vec4 colour = u_lights[i*4 + 1];
		vec4 dirOuter = u_lights[i*4 + 2];
		vec4 typeSlope = u_lights[i*4 + 3];
		vec3 L;
		float atten;
		if(typeSlope.x > 1.5){
			L = -dirOuter.xyz;
			atten = 1.0;
		}else{
			vec3 d = posRange.xyz - worldPos;
			float d2 = dot(d, d);
			float inv = inversesqrt(max(d2, 1e-6));
			L = d*inv;
			float t = clamp(1.0 - d2*posRange.w, 0.0, 1.0);
			atten = t*t;
		}
		float cone = 1.0;
		if(typeSlope.x > 0.5 && typeSlope.x < 1.5)
			cone = clamp((dot(-L, dirOuter.xyz) - dirOuter.w)*typeSlope.y,
			             0.0, 1.0);
		float ndl = clamp(dot(N, L), 0.0, 1.0);
		sum += colour.rgb*(albedo*(ndl*atten*cone*gain*colour.w));
	}
	return sum;
}

// Karis' analytic fit of the split-sum environment BRDF.
vec2
EnvBRDF(float NoV, float rough)
{
	vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
	vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
	vec4 r = rough*c0 + c1;
	float a004 = min(r.x*r.x, exp2(-9.28*NoV))*r.x + r.y;
	return vec2(-1.04, 1.04)*a004 + r.zw;
}

float
DistributionGGX(float NoH, float a)
{
	float a2 = a*a;
	float d = NoH*NoH*(a2 - 1.0) + 1.0;
	return a2/(PI*d*d);
}

float
VisibilitySmith(float NoV, float NoL, float rough)
{
	float k = (rough + 1.0)*(rough + 1.0)/8.0;
	return (NoV/(NoV*(1.0 - k) + k))*(NoL/(NoL*(1.0 - k) + k));
}

void
main(void)
{
	// The uv the albedo is sampled with, and therefore the uv every extra map
	// of this material is sampled with: GL uploads a raster with its rows
	// reversed, so V is flipped once here and nowhere else. The tangent frame
	// below takes its derivatives of this same pair, which is what keeps the
	// relief agreeing with the texture instead of running backwards.
	vec2 uv = vec2(v_tex0.x, 1.0 - v_tex0.y);
	vec4 t0 = texture(tex0, uv);
	vec3 base = t0.rgb;
	float alpha = v_color.a*t0.a;
	DoAlphaTest(alpha);

	// The normal: the vertex one when the geometry has it, otherwise the
	// triangle's own from the screen-space derivatives of the world position,
	// turned towards the eye because a derivative normal has no side.
	vec3 V = normalize(u_eye - v_world);
	vec3 N = v_normal;
	float nlen = length(N);
	int derived = 0;
	if(nlen > 1e-3)
		N = N/nlen;
	else{
		N = normalize(cross(dFdx(v_world), dFdy(v_world)));
		if(dot(N, V) < 0.0)
			N = -N;
		derived = 1;
	}

	// The material table's normal map, if this texture has one. World geometry
	// carries no tangents and no bitangents, so the surface's own tangents are
	// solved from the screen-space derivatives of the world position and of the
	// map's uv: the standard "bump mapping unparametrized surfaces" frame.
	//
	// The uv is the map's own, albedo uv times the table's tiling, which is what
	// lets a 20 m ground tile carry something a metre wide. The derivatives are
	// taken before any branch, because they are only defined in uniform flow.
	// Two things are measured per fragment because they are what turns a normal
	// map into a smear, and both fade the perturbation out rather than draw one:
	//
	//   normalOrtho  how close the uv mapping is to two independent axes. A
	//                mapping that collapses onto a line (det -> 0) has no
	//                tangent frame at all.
	//   footPrint    texels per pixel along the coarser axis. A map minified
	//                past a few texels per pixel cannot be filtered here: it has
	//                no mips, so what comes back is aliasing, not relief.
	vec2 suv;
	if(u_coralNormalSize.z > 0.5){
		// World projection: the surface's dominant axis picks the plane, and the
		// map is tiled in metres. Half of Vice City's ground quads map a street
		// onto one tile with one axis barely varying, and no scale can rescue a
		// mapping like that.
		vec3 an = abs(N);
		suv = an.y >= max(an.x, an.z) ? v_world.xz
		    : (an.x >= an.z ? v_world.zy : v_world.xy);
	}else
		suv = uv;
	vec2 nuv = suv * u_coralNormal.zw;
	vec2 d1 = dFdx(nuv);
	vec2 d2 = dFdy(nuv);
	float l1 = length(d1);
	float l2 = length(d2);
	float det = d1.x*d2.y - d1.y*d2.x;
	float normalOrtho = abs(det) / max(l1*l2, 1e-20);
	float footPrint = max(l1*u_coralNormalSize.x, l2*u_coralNormalSize.y);
	float usedNormal = 0.0;
	if(u_coralNormal.x > 0.5)
		usedNormal = smoothstep(0.10, 0.35, normalOrtho) *
		             (1.0 - smoothstep(3.0, 12.0, footPrint));
	if(usedNormal > 0.002){
		if(abs(det) < 1e-12)
			det = 1e-12;
		vec3 dp1 = dFdx(v_world);
		vec3 dp2 = dFdy(v_world);
		// dP/du and dP/dv: world distance per unit of uv, on each axis.
		vec3 pu = (dp1*d2.y - dp2*d1.y) / det;
		vec3 pv = (dp2*d1.x - dp1*d2.x) / det;
		/*
		 * A normal map can be stored three ways and the decode works for all of
		 * them without a flag, because the table's `format` is a property of the
		 * file and not of the draw:
		 *   colour/RGBA8  x, y, z in RGB          (blue is the height of z)
		 *   BC5 (GL3)     x in red, y in green    (blue is 0, alpha is 1)
		 *   DXT5 (D3D9)   y in green, x in alpha  (blue is 0)
		 * What separates them is the two channels the two channel forms zero
		 * out: a negative blue means z was not stored, and an alpha below 1
		 * means x was put in the alpha block instead of the colour one.
		 */
		vec4 texel = texture(tex4, nuv);
		vec3 n = texel.rgb*2.0 - 1.0;
		if(texel.a < 0.9995)
			n.x = texel.a*2.0 - 1.0;
		if(n.z < 0.0)
			n.z = sqrt(max(0.0, 1.0 - dot(n.xy, n.xy)));
		n.xy *= u_coralNormal.y * usedNormal;
		// Dividing by the squared length is the whole trick: a uv axis stretched
		// over twenty metres contributes twenty times less than an unstretched
		// one, so the relief cannot swing along it. A max-normalised frame keeps
		// the stretch instead, which is the smear.
		vec3 pert = n.x*pu / max(dot(pu, pu), 1e-12) +
		            n.y*pv / max(dot(pv, pv), 1e-12);
		N = normalize(N*n.z + pert - N*dot(N, pert));
	}
	float NoV = max(dot(N, V), 1e-4);

	/*
	 * The standard set, sampled where the normal map is sampled: one texture,
	 * four channels. R occlusion, G roughness, B metalness, A height - the glTF
	 * order with height taking the alpha, since glTF has none and this pipeline
	 * carries one.
	 *
	 * A channel the table did not name keeps the scalar, and every channel fades
	 * back to that scalar where the map is minified past a few texels per pixel:
	 * these textures have no mips, so what a distant surface samples is
	 * aliasing, and its roughness would shimmer instead of averaging out. The
	 * same gate the normal map uses, on the same uv.
	 */
	vec4 mapTexel = texture(tex6, nuv);
	float mapFade = 1.0 - smoothstep(3.0, 12.0, footPrint);
	float roughPixel = mix(roughness, mapTexel.g, u_coralMaps.z*mapFade);
	float metalPixel = mix(metalness, mapTexel.b, u_coralMaps.w*mapFade);
	float aoPixel = mix(1.0, mapTexel.r, u_coralMaps.y*u_coralMapsMisc.y*mapFade);
	// A map that is not bound samples as zero; the flags are zero with it, so
	// every mix above keeps its scalar and this goes unused.
	vec3 emissiveTexel = mix(vec3(1.0), texture(tex7, nuv).rgb, u_coralMapsMisc.x);

	/*
	 * The environment light at this pixel, times how much sky it can see.
	 *
	 * The occlusion term is where the two halves of the same idea meet: the
	 * material's own occlusion channel and CoralAO's screen-space sky
	 * visibility. They must be combined, never multiplied one after the other -
	 * one crevice does not get darker twice for one reason. The D3D9 half has
	 * the screen-space term today and does exactly that with min(); this half
	 * still reads the ambient alone, so when the sky term lands here it is
	 * min()ed with aoPixel in this same expression and the ambient is still
	 * multiplied once.
	 */
	vec3 env = u_ambient.rgb*aoPixel;

	vec3 L = normalize(u_sunDir.xyz);
	float NoL = clamp(dot(N, L), 0.0, 1.0);
	// A fraction of the sun is 0..1 whatever the module publishes today.
	// A car or a ped stands on a surface; its own light-space depth is nearer
	// the sun than the ground it covers, so the map says 'nothing in front of
	// me' and the object stays lit while the ground at its feet is shadowed.
	// Objects sample the factor where they meet the world, the world its own
	// surface.
	vec3 receiver = v_world;
	if(derived == 0)
		receiver -= vec3(0.0, 0.0, OBJECT_LIFT);
	float shadow = clamp(CoralShadowFactor(receiver, N), 0.0, 1.0);

	vec3 color;
	int displaySpace = 0;

	if(derived == 1){
		// The world: the bake tints the albedo and is not a light. What lights
		// the surface is the sun on its triangle normal, the sky's ambient, and
		// whatever lamps reach it.
		vec3 tint = mix(vec3(1.0), clamp(v_color.rgb, 0.0, 1.0), TINT_AMOUNT);
		vec3 albedo = SrgbToLinear(base*u_matColor.rgb*tint);
		if(hasLightMap > 0.5)
			albedo *= mix(vec3(1.0),
			              texture(tex1, vec2(v_tex1.x, 1.0 - v_tex1.y)).rgb,
			              lightMapMul);
		/*
		 * The metallic/roughness response. The building path is diffuse-only,
		 * because the map's surfaces carry no roughness to drive a specular lobe
		 * with. A table that names a roughness or a metalness map supplies that
		 * number per pixel, so the same BRDF the objects use runs here too; a
		 * surface whose table names neither keeps exactly the shading it had.
		 */
		float mapSpec = clamp(u_coralMaps.z + u_coralMaps.w, 0.0, 1.0);
		float keepDiffuse = 1.0 - metalPixel*mapSpec;
		vec3 lit = albedo*(u_ambient.rgb + u_sunColor.rgb*(NoL*shadow))*keepDiffuse;
		lit += CoralLights(N, v_world, albedo)*keepDiffuse;
		if(mapSpec > 0.002){
			float rough = clamp(roughPixel, 0.03, 1.0);
			float a = rough*rough;
			vec3 f0 = mix(vec3(0.04), albedo, metalPixel);
			vec3 H = normalize(V + L);
			float NoH = clamp(dot(N, H), 0.0, 1.0);
			float VoH = clamp(dot(V, H), 0.0, 1.0);
			vec3 Fs = f0 + (1.0 - f0)*pow(1.0 - VoH, 5.0);
			float D = DistributionGGX(NoH, a);
			float vis = VisibilitySmith(NoV, max(NoL, 1e-4), rough);
			vec3 spec = D*vis*Fs*u_sunColor.rgb*NoL*shadow/(4.0*NoV);
			// The sky's reflection, occluded by the same term the ambient is: a
			// crevice does not see the sky to reflect it either.
			vec3 R = reflect(-V, N);
			vec2 ab = EnvBRDF(NoV, rough);
			spec += SkyRadiance(R, rough)*(f0*ab.x + ab.y)*aoPixel;
			lit += spec*mapSpec;
		}
		if(u_emissiveParams.x > 0.5)
			lit += u_emissiveColor.rgb*u_emissiveParams.y*emissiveTexel;
		if(hasGloss > 0.5){
			vec3 gloss = texture(tex2, uv).rgb;
			float fres = 0.04 + 0.96*pow(1.0 - NoV, 5.0);
			lit += gloss*glossMul*fres*(u_ambient.rgb + u_sunColor.rgb*NoL);
		}
		if(hdrTarget > 0.5)
			color = lit*ldrExposure;
		else{
			color = LinearToSrgb(min(lit, vec3(1.0)));
			displaySpace = 1;
		}
	}else{
		// A surface with real normals: the full model.
		vec3 albedo = SrgbToLinear(base*u_matColor.rgb);
		if(hasLightMap > 0.5)
			albedo *= mix(vec3(1.0),
			              texture(tex1, vec2(v_tex1.x, 1.0 - v_tex1.y)).rgb,
			              lightMapMul);

		float rough = clamp(roughPixel, 0.03, 1.0);
		float a = rough*rough;
		vec3 f0 = mix(vec3(0.04), albedo, metalPixel);

		vec3 H = normalize(V + L);
		float NoH = clamp(dot(N, H), 0.0, 1.0);
		float VoH = clamp(dot(V, H), 0.0, 1.0);
		vec3 Fs = f0 + (1.0 - f0)*pow(1.0 - VoH, 5.0);
		float D = DistributionGGX(NoH, a);
		float vis = VisibilitySmith(NoV, max(NoL, 1e-4), rough);
		vec3 kD = (1.0 - Fs)*(1.0 - metalPixel);

		// The same daylight balance as the world: the sun carries the light and
		// the sky is the minor term, so a cast shadow costs a car or a ped the
		// same fraction it costs the road they stand on.
		vec3 sun = u_sunColor.rgb;
		color = kD*albedo*(u_ambient.rgb + sun*NoL*shadow);
		color += D*vis*Fs*sun*NoL*shadow/(4.0*NoV);
		color += CoralLights(N, v_world, albedo)*(kD*PI);

		vec3 R = reflect(-V, N);
		vec2 ab = EnvBRDF(NoV, rough);
		color += SkyRadiance(R, rough)*(f0*ab.x + ab.y);

		if(hasGloss > 0.5){
			vec3 gloss = SrgbToLinear(texture(tex2, uv).rgb);
			float fres = 0.04 + 0.96*pow(1.0 - NoV, 5.0);
			color += gloss*glossMul*fres;
		}

		// The object's own emission, the same term as the world's.
		if(u_emissiveParams.x > 0.5)
			color += u_emissiveColor.rgb*u_emissiveParams.y*emissiveTexel;

		color *= ldrExposure;
		if(hdrTarget < 0.5)
			color = LinearToSrgb(ToneCurve(color));
	}

	vec3 preOut = clamp(color, 0.0, 1.0);
	vec3 fog = displaySpace == 1 ? u_fogColor.rgb : SrgbToLinear(u_fogColor.rgb);
	color = mix(fog, color, v_fog);

	if(debugView > 0.5){
		if(debugView < 1.5)
			color = base;
		else if(debugView < 2.5)
			color = N*0.5 + 0.5;
		else if(debugView < 3.5)
			color = v_color.rgb;
		else if(debugView < 4.5)
			color = vec3(clamp(shadow, 0.0, 1.0));
		else if(debugView < 5.5)
			color = v_color.rgb;
		else if(debugView < 6.5)
			color = vec3(v_fog);
		else if(debugView < 7.5)
			color = vec3(float(derived), metalPixel, roughPixel);
		else if(debugView < 8.5)
			color = preOut;
		else if(debugView > 14.5 && debugView < 15.5)
			// The occlusion the ambient is multiplied by. 9..14 are the D3D9
			// half's per-term views; this one exists on both because it is the
			// pair the AO test needs.
			color = vec3(aoPixel);
		else
			color = clamp(u_sunColor.rgb, 0.0, 1.0);
	}

	color = clamp(color, 0.0, 1.0);
	FRAGCOLOR(vec4(color, alpha));
}
