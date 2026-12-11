// Coral's shading, the D3D9 side of coralPbr.frag: the same model and the same
// two halves, in shader model 3 with its registers written out.
//
// Brightness is the sum of the lights and nothing else. The sun is lit on the
// surface's normal - the vertex normal where the geometry has one, otherwise
// the triangle's own from the screen-space derivatives of the world position,
// which is what gives Vice City's normal-less world a real per-triangle normal.
// The sky is an ambient light. The rest is the lights in data/lights.toml and
// the map's 2dfx lights. The vertex colour is a tint on the albedo, never
// exposure: a surface no light reaches is black, on purpose.
//
//   c40  metalness, roughness, lightmap strength, gloss strength
//   c41  has gloss, has lightmap, the material's ambient, unused
//   c42  LDR exposure, HDR target on, daylight (debug), debug view
//   c43  sun direction (xyz: towards the sun)
//   c44  sunlight (linear)
//   c45  zenith radiance, c46 horizon, c47 ground bounce
//   c48  the material colour, c49 the eye position,
//   c50  the sky's ambient level (the up-facing term of c55/c56)
//   c51  the material table's normal map: x has one, y how strong,
//        z/w how many times it repeats over the albedo's own uv
//   c52  emission: x emissive, y strength (the shading side consumes it)
//   c53  emission colour, linear
//   c54  the normal map's width and height in pixels
//   c55  the ambient's constant band, c56 the band that follows the normal's
//        height - together ambient(n) = c55 + c56*n.y
//   c57  x: how much of the sky occlusion texture reaches the ambient
//   c58  the standard set: x has a packed map, y carries occlusion, z carries
//        roughness, w carries metalness
//   c59  x has an emissive map, y the occlusion dial, z/w unused
//   c60..c123  sixteen lights, four registers each
//   c124 x: light count, y: light gain
//
// The sun shadow map and its 3x3 PCF come from CoralShadow's include, which
// declares its own registers (c24..c30, sampler s7).
sampler2D tex0 : register(s0);
sampler2D tex1 : register(s1);
sampler2D tex2 : register(s2);
// The material table's normal map; s3 is free because the shadow map is s7.
sampler2D tex3 : register(s3);
// CoralAO's sky visibility for this frame, half resolution, in screen space.
sampler2D skyVisTex : register(s4);
/*
 * The standard set's four scalar maps as one RGBA texture: R occlusion,
 * G roughness, B metalness, A height. One sampler for all four is the point -
 * the four maps a free PBR material ships would otherwise cost four.
 */
sampler2D mapTex : register(s5);
// The emissive map, which is a colour and so is not part of the packed one.
sampler2D emissiveTex : register(s8);

float4 coralMat : register(c40);
float4 coralFlags : register(c41);
float4 coralMisc : register(c42);
float4 sunDir : register(c43);
float4 sunColor : register(c44);
float4 skyTop : register(c45);
float4 skyHorizon : register(c46);
float4 ground : register(c47);
float4 coralMatColour : register(c48);
float4 eyePos : register(c49);
float4 ambient : register(c50);
float4 coralNormal : register(c51);
float4 emissionParams : register(c52);
float4 emissionColour : register(c53);
float4 coralNormalSize : register(c54);
float4 ambientC0 : register(c55);
float4 ambientC1 : register(c56);
float4 occlusionParams : register(c57);
float4 materialMaps : register(c58);
float4 materialMisc : register(c59);
float4 coralLights[64] : register(c60);
float4 lightParams : register(c124);
float4 fogColor : register(c0);

#include "coralShadow.inc"

struct PS_in {
	float3 TexCoord0	: TEXCOORD0;
	float2 TexCoord1	: TEXCOORD1;
	float3 WorldPos		: TEXCOORD2;
	float3 Normal		: TEXCOORD3;
	float4 Color		: COLOR0;
	float2 ScreenUV		: TEXCOORD4;
};

#define metalness	(coralMat.x)
#define roughness	(coralMat.y)
#define lightMapMul	(coralMat.z)
#define glossMul	(coralMat.w)

#define hasGloss	(coralFlags.x)
#define hasLightMap	(coralFlags.y)
#define surfAmbient	(coralFlags.z)

#define ldrExposure	(coralMisc.x)
#define hdrTarget	(coralMisc.y)
#define daylight	(coralMisc.z)
#define debugView	(coralMisc.w)

#define PI 3.14159265
#define CORAL_LIGHT_MAX 16
// How much of the baked vertex colour survives as a tint on the albedo. The bake
// is daylight, and using it as anything more is what made Coral look like the
// old renderer wearing a new shader.
#define TINT_AMOUNT 0.35
// How far below an object's own pixels its shadow is sampled: roughly the height
// of a car body or a ped above the pavement it stands on.
#define OBJECT_LIFT 1.6

float3 ToLinear(float3 c)
{
	return pow(max(c, 0.0), 2.2);
}

float3 ToSrgb(float3 c)
{
	return pow(max(c, 0.0), 1.0/2.2);
}

// Narkowicz's ACES fit divided by its own value at white, so a surface the game
// drew as white comes back white instead of grey.
float3 ToneCurve(float3 x)
{
	float3 c = saturate((x*(2.51*x + 0.03))/(x*(2.43*x + 0.59) + 0.14));
	return c*(1.0/0.8035);
}

float3 SkyRadiance(float3 dir, float rough)
{
	float up = dir.y*0.5 + 0.5;
	float3 sky = lerp(skyHorizon.rgb, skyTop.rgb, up*up);
	float3 blur = lerp(skyHorizon.rgb, skyTop.rgb, 0.5);
	sky = lerp(sky, blur, sqrt(rough));
	return lerp(ground.rgb, sky, smoothstep(-0.25, 0.15, dir.y));
}

float3 SkyIrradiance(float3 n)
{
	float up = n.y*0.5 + 0.5;
	float3 sky = lerp(skyHorizon.rgb, skyTop.rgb, up*up);
	return lerp(ground.rgb, sky, smoothstep(-0.2, 0.25, n.y));
}

// The hour's environment light at a normal, as the two bands Coral built from
// this hour's own colours: the constant, and the part that follows the normal's
// height. An up-facing surface sees the sky, a wall half sky and half the
// ground's bounce, an underside mostly the bounce - the ground's own albedo is
// already on it, which is what makes it warm where the sky is cool.
//
// A single colour cannot express that; that is what made every surface in shade
// the same flat wash.
float3 AmbientLight(float3 n)
{
	return max(ambientC0.rgb + ambientC1.rgb*n.y, 0.0);
}

// How much of the sky this pixel can see: CoralAO's wide hemisphere over the
// depth buffer, 1 in the open and lower under an awning or at the foot of a
// wall. The composite's contact term is the same idea at a metre instead of ten.
// With AO off the strength is 0 and this is exactly 1.
float SkyVisibility(float2 uv)
{
	float amount = saturate(occlusionParams.x);
	if(amount < 1e-4)
		return 1.0;
	return lerp(1.0, tex2D(skyVisTex, uv).r, amount);
}

// Karis' analytic fit of the split-sum environment BRDF.
float2 EnvBRDF(float NoV, float rough)
{
	float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
	float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
	float4 r = rough*c0 + c1;
	float a004 = min(r.x*r.x, exp2(-9.28*NoV))*r.x + r.y;
	return float2(-1.04, 1.04)*a004 + r.zw;
}

// One light record: position and 1/range^2, colour and intensity, direction and
// cos(outer cone), type and the cone's slope. Type 0 is a point light, 1 a spot,
// 2 a directional.
float3 CoralLights(float3 N, float3 worldPos, float3 albedo)
{
	float count = lightParams.x;
	float gain = lightParams.y;
	float3 sum = float3(0.0, 0.0, 0.0);
	[loop] for(int i = 0; i < CORAL_LIGHT_MAX; i++){
		if(float(i) >= count)
			break;
		float4 posRange = coralLights[i*4 + 0];
		float4 colour = coralLights[i*4 + 1];
		float4 dirOuter = coralLights[i*4 + 2];
		float4 typeSlope = coralLights[i*4 + 3];
		float3 L;
		float atten;
		if(typeSlope.x > 1.5){
			L = -dirOuter.xyz;
			atten = 1.0;
		}else{
			float3 d = posRange.xyz - worldPos;
			float d2 = dot(d, d);
			float inv = rsqrt(max(d2, 1e-6));
			L = d*inv;
			float t = saturate(1.0 - d2*posRange.w);
			atten = t*t;
		}
		float cone = 1.0;
		if(typeSlope.x > 0.5 && typeSlope.x < 1.5)
			cone = saturate((dot(-L, dirOuter.xyz) - dirOuter.w)*typeSlope.y);
		float ndl = saturate(dot(N, L));
		sum += colour.rgb*(albedo*(ndl*atten*cone*gain*colour.w));
	}
	return sum;
}

float DistributionGGX(float NoH, float a)
{
	float a2 = a*a;
	float d = NoH*NoH*(a2 - 1.0) + 1.0;
	return a2/(PI*d*d);
}

float VisibilitySmith(float NoV, float NoL, float rough)
{
	float k = (rough + 1.0)*(rough + 1.0)/8.0;
	return (NoV/(NoV*(1.0 - k) + k))*(NoL/(NoL*(1.0 - k) + k));
}

float4 main(PS_in input) : COLOR
{
	float2 uv = input.TexCoord0.xy;
	float4 t0 = tex2D(tex0, uv);
	float3 base = t0.rgb;
	float alpha = input.Color.a*coralMatColour.a*t0.a;

	// The normal: the vertex one when the geometry has it, otherwise the
	// triangle's own from the screen-space derivatives of the world position,
	// turned towards the eye because a derivative normal has no side.
	float3 V = normalize(eyePos.xyz - input.WorldPos);
	float3 N = input.Normal;
	float nlen = length(N);
	float derived = 0.0;
	if(nlen > 1e-3)
		N = N/nlen;
	else{
		N = normalize(cross(ddx(input.WorldPos), ddy(input.WorldPos)));
		if(dot(N, V) < 0.0)
			N = -N;
		derived = 1.0;
	}

	// The material table's normal map, if this texture has one. World geometry
	// carries no tangents, so the surface's own tangents are solved from the
	// screen-space derivatives of the world position and of the map's uv: the
	// standard "bump mapping unparametrized surfaces" frame. D3D9 needs no V
	// flip, so the uv here is the one the albedo sample used.
	//
	// The derivatives are taken before any branch: ddx/ddy in flow control that
	// the compiler cannot prove uniform is undefined, and a shader that takes
	// them inside the `has a map` test gets whatever the lanes agree on.
	//
	// Two things are measured per fragment because they are what turns a normal
	// map into a smear, and both fade the perturbation out rather than draw it:
	// `normalOrtho` is how close the uv mapping is to two independent axes (a
	// mapping collapsed onto a line has no tangent frame), `footPrint` is texels
	// per pixel along the coarser axis (a map minified past a few texels per
	// pixel has no mips here, so what comes back is aliasing).
	float2 suv;
	if(coralNormalSize.z > 0.5){
		// World projection: the surface's dominant axis picks the plane, and the
		// map is tiled in metres. Half of Vice City's ground quads map a street
		// onto one tile with one axis barely varying, and no scale can rescue a
		// mapping like that.
		float3 an = abs(N);
		suv = an.y >= max(an.x, an.z) ? input.WorldPos.xz
		    : (an.x >= an.z ? input.WorldPos.zy : input.WorldPos.xy);
	}else
		suv = uv;
	float2 nuv = suv * coralNormal.zw;
	float2 d1 = ddx(nuv);
	float2 d2 = ddy(nuv);
	float l1 = length(d1);
	float l2 = length(d2);
	float det = d1.x*d2.y - d1.y*d2.x;
	float normalOrtho = abs(det) / max(l1*l2, 1e-20);
	float footPrint = max(l1*coralNormalSize.x, l2*coralNormalSize.y);
	float usedNormal = 0.0;
	if(coralNormal.x > 0.5)
		usedNormal = smoothstep(0.10, 0.35, normalOrtho) *
		             (1.0 - smoothstep(3.0, 12.0, footPrint));
	if(usedNormal > 0.002){
		if(abs(det) < 1e-12)
			det = 1e-12;
		float3 dp1 = ddx(input.WorldPos);
		float3 dp2 = ddy(input.WorldPos);
		// dP/du and dP/dv: world distance per unit of uv, on each axis.
		float3 pu = (dp1*d2.y - dp2*d1.y) / det;
		float3 pv = (dp2*d1.x - dp1*d2.x) / det;
		// A normal map can be stored three ways and the decode has to work for
		// all of them without a flag, because the table's `format` is a
		// property of the file, not of the draw:
		//   colour/RGBA8  x, y, z in RGB          (blue is the height of z)
		//   BC5 (GL3)     x in red, y in green    (blue is 0, alpha is 1)
		//   DXT5 (D3D9)   y in green, x in alpha  (blue is 0)
		// What separates them is the two channels the two channel forms zero
		// out: a negative blue means z was not stored, and an alpha below 1
		// means x was put in the alpha block instead of the colour one.
		float4 texel = tex2D(tex3, nuv);
		float3 n = texel.rgb*2.0 - 1.0;
		if(texel.a < 0.9995)
			n.x = texel.a*2.0 - 1.0;
		if(n.z < 0.0)
			n.z = sqrt(saturate(1.0 - dot(n.xy, n.xy)));
		n.xy *= coralNormal.y * usedNormal;
		// Dividing by the squared length is the whole trick: a uv axis stretched
		// over twenty metres contributes twenty times less, so the relief cannot
		// swing along it. A max-normalised frame keeps the stretch instead,
		// which is the smear.
		float3 pert = n.x*pu / max(dot(pu, pu), 1e-12) +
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
	 * A channel the table did not name keeps the scalar from c40, and every
	 * channel fades back to that scalar where the map is minified past a few
	 * texels per pixel: these textures have no mips, so what a distant surface
	 * would sample is aliasing, and its roughness would shimmer instead of
	 * averaging out. The same gate the normal map uses, on the same uv.
	 */
	float4 mapTexel = tex2D(mapTex, nuv);
	float mapFade = 1.0 - smoothstep(3.0, 12.0, footPrint);
	float roughPixel = lerp(roughness, mapTexel.g, materialMaps.z*mapFade);
	float metalPixel = lerp(metalness, mapTexel.b, materialMaps.w*mapFade);
	float aoPixel = lerp(1.0, mapTexel.r, materialMaps.y*materialMisc.y*mapFade);
	// A map that is not bound samples as zero; the flags are zero with it, so
	// every lerp above keeps its scalar and this goes unused.
	float3 emissiveTexel = lerp(float3(1.0, 1.0, 1.0), tex2D(emissiveTex, nuv).rgb,
	                            materialMisc.x);

	/*
	 * The environment light at this pixel: the two bands, times how much sky it
	 * can see. There is one occlusion term and one multiply, on purpose:
	 * CoralAO's screen-space visibility and the material's own occlusion
	 * channel are two estimates of the same sky term, so they are combined with
	 * min rather than multiplied. Multiplying both would darken a crevice under
	 * an awning twice for one reason.
	 */
	float skyVis = SkyVisibility(input.ScreenUV);
	float occlusion = min(skyVis, aoPixel);
	float3 env = AmbientLight(N)*occlusion;

	float3 L = normalize(sunDir.xyz);
	float NoL = saturate(dot(N, L));
	// A fraction of the sun is 0..1 whatever the module publishes today.
	// A car or a ped stands on a surface; it does not float in front of it. Its
	// own light-space depth is nearer the sun than the ground it covers, so the
	// map - which holds the ground and the buildings, not the object - says
	// "nothing in front of me" and the object stays lit while the ground at its
	// feet is in shadow. The object samples the factor where it meets the world,
	// a receiver height below the pixel; the world samples its own surface.
	float3 receiver = input.WorldPos;
	if(derived < 0.5)
		receiver -= float3(0.0, 0.0, OBJECT_LIFT);
	float shadow = saturate(CoralShadowFactor(receiver, N));

	float3 color;
	float displaySpace = 0.0;
	float3 preOut = float3(0.0, 0.0, 0.0);

	if(derived > 0.5){
		// The world: the bake tints the albedo and is not a light. What lights
		// the surface is the sun on its triangle normal, the sky's ambient, and
		// whatever lamps reach it.
		float3 tint = lerp(float3(1.0, 1.0, 1.0), saturate(input.Color.rgb),
		                   TINT_AMOUNT);
		float3 albedo = ToLinear(base*coralMatColour.rgb*tint);
		if(hasLightMap > 0.5)
			albedo *= lerp(float3(1.0, 1.0, 1.0),
			               tex2D(tex1, input.TexCoord1.xy).rgb,
			               lightMapMul);
		float3 termAmb = albedo*env;
		float3 termSun = albedo*sunColor.rgb*(NoL*shadow);
		float3 termPts = CoralLights(N, input.WorldPos, albedo);
		/*
		 * The metallic/roughness response. The building path has always been
		 * diffuse-only, because the map's surfaces carry no roughness to drive a
		 * specular lobe with. A table that names a roughness or a metalness map
		 * supplies that number per pixel, so the same BRDF the objects use runs
		 * here too; a surface whose table names neither keeps exactly the
		 * shading it had, which is what makes "no maps" the same frame as before
		 * these files existed.
		 */
		float mapSpec = saturate(materialMaps.z + materialMaps.w);
		float keepDiffuse = 1.0 - metalPixel*mapSpec;
		float3 spec = float3(0.0, 0.0, 0.0);
		if(mapSpec > 0.002){
			float rough = clamp(roughPixel, 0.03, 1.0);
			float a = rough*rough;
			float3 f0 = lerp(float3(0.04, 0.04, 0.04), albedo, metalPixel);
			float3 H = normalize(V + L);
			float NoH = saturate(dot(N, H));
			float VoH = saturate(dot(V, H));
			float3 Fs = f0 + (1.0 - f0)*pow(1.0 - VoH, 5.0);
			float D = DistributionGGX(NoH, a);
			float vis = VisibilitySmith(NoV, max(NoL, 1e-4), rough);
			spec = D*vis*Fs*sunColor.rgb*NoL*shadow/(4.0*NoV);
			// The sky's reflection, occluded by the same single term the ambient
			// is: a crevice does not see the sky to reflect it either.
			float3 R = reflect(-V, N);
			float2 ab = EnvBRDF(NoV, rough);
			spec += SkyRadiance(R, rough)*(f0*ab.x + ab.y)*occlusion;
		}
		float3 lit = (termAmb + termSun + termPts)*keepDiffuse + spec*mapSpec;
		// A surface that is its own light. The map, when there is one, is the
		// emission's colour and the table's colour tints it; the scalar form is
		// the same term with white in its place.
		if(emissionParams.x > 0.5)
			lit += emissionColour.rgb*emissionParams.y*emissiveTexel;
		if(hasGloss > 0.5){
			float3 gloss = tex2D(tex2, uv).rgb;
			float fres = 0.04 + 0.96*pow(1.0 - NoV, 5.0);
			lit += gloss*glossMul*fres*(env + sunColor.rgb*NoL);
		}
		// The terms as numbers, before exposure and before the fog: 9 ambient,
		// 10 sun, 11 point lights, 12 the total. Written linear (not sRGB) so a
		// crop mean over 255 is the term itself. 13 is the environment light with
		// no albedo on it - the ambient at this pixel's own normal - 14 is the
		// sky visibility alone, and 15 the occlusion the ambient is actually
		// multiplied by (the two combined, with the material's own channel in
		// it), so "how much darker in the crevice" is a number and not an
		// impression.
		if(debugView > 8.5 && debugView < 15.5){
			float3 term = debugView < 9.5 ? termAmb
			              : debugView < 10.5 ? termSun
			              : debugView < 11.5 ? termPts
			              : debugView < 12.5 ? lit
			              : debugView < 13.5 ? env
			              : debugView < 14.5 ? SkyVisibility(input.ScreenUV).xxx
			              : occlusion.xxx;
			return float4(min(term, float3(1.0, 1.0, 1.0)), 1.0);
		}
		if(hdrTarget > 0.5)
			color = lit*ldrExposure;
		else{
			color = ToSrgb(min(lit, float3(1.0, 1.0, 1.0)));
			displaySpace = 1.0;
		}
	}else{
		// A surface with real normals: the full model.
		float3 albedo = ToLinear(base*coralMatColour.rgb);
		if(hasLightMap > 0.5)
			albedo *= lerp(float3(1.0, 1.0, 1.0),
			               tex2D(tex1, input.TexCoord1.xy).rgb,
			               lightMapMul);

		float rough = clamp(roughPixel, 0.03, 1.0);
		float a = rough*rough;
		float3 f0 = lerp(float3(0.04, 0.04, 0.04), albedo, metalPixel);

		float3 H = normalize(V + L);
		float NoH = saturate(dot(N, H));
		float VoH = saturate(dot(V, H));
		float3 Fs = f0 + (1.0 - f0)*pow(1.0 - VoH, 5.0);
		float D = DistributionGGX(NoH, a);
		float vis = VisibilitySmith(NoV, max(NoL, 1e-4), rough);
		float3 kD = (1.0 - Fs)*(1.0 - metalPixel);

		// The same daylight balance as the world: the sun carries the light and
		// the sky is the minor term, so a cast shadow costs a car or a ped the
		// same fraction it costs the road they stand on. The environment term is
		// this surface's own ambient - the bands at its own normal, and how much
		// sky it can see - not one flat colour for every surface in the frame.
		float3 sun = sunColor.rgb;
		color = kD*albedo*(env + sun*NoL*shadow);
		color += D*vis*Fs*sun*NoL*shadow/(4.0*NoV);
		color += CoralLights(N, input.WorldPos, albedo)*(kD*PI);

		float3 R = reflect(-V, N);
		float2 ab = EnvBRDF(NoV, rough);
		color += SkyRadiance(R, rough)*(f0*ab.x + ab.y);

		if(hasGloss > 0.5){
			float3 gloss = ToLinear(tex2D(tex2, uv).rgb);
			float fres = 0.04 + 0.96*pow(1.0 - NoV, 5.0);
			color += gloss*glossMul*fres;
		}

		// The object's own emission, the same term as the world's.
		if(emissionParams.x > 0.5)
			color += emissionColour.rgb*emissionParams.y*emissiveTexel;

		color *= ldrExposure;
		if(hdrTarget < 0.5)
			color = ToSrgb(ToneCurve(color));
	}

	preOut = saturate(color);
	float3 fog = displaySpace > 0.5 ? fogColor.rgb : ToLinear(fogColor.rgb);
	color = lerp(fog, color, input.TexCoord0.z);

	if(debugView > 0.5){
		if(debugView < 1.5)
			color = base;
		else if(debugView < 2.5)
			color = N*0.5 + 0.5;
		else if(debugView < 3.5)
			color = input.Color.rgb;
		else if(debugView < 4.5)
			color = saturate(shadow).xxx;
		else if(debugView < 5.5)
			color = input.Color.rgb;
		else if(debugView < 6.5)
			color = input.TexCoord0.z.xxx;
		else if(debugView < 7.5)
			color = float3(derived, metalPixel, roughPixel);
		else if(debugView < 8.5)
			color = preOut;
		else
			color = saturate(sunColor);
	}

	return float4(color, alpha);
}
