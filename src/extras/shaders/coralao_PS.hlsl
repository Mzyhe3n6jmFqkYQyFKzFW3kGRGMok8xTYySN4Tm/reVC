// Coral's ambient occlusion: the screen space passes over the depth prepass.
// One file, five entry points on shader model 3, so the dynamic sample loop is
// legal:
//
//   Depth      pack the prepass's camera distance into red and green
//   DepthClip  the same, with the material's alpha tested away first
//   AO         hemisphere taps over the depth buffer, one per kernel sample
//   Blur       depth aware five by five blur of the raw AO
//   Composite  the multiplier the frame is drawn with, or the raw buffer
//
// The depth encoding is 16 bits over the camera distance range: red is the high
// byte and green the low one, so the packed value round trips exactly through
// the 8 bit channels. The decode undoes the target's own 255 steps.
//
// Normals are rebuilt from the derivatives of the reconstructed view position
// instead of being stored: the world in this engine is prelit and has no
// normals at all, and a derivative is right for every surface the prepass drew
// without a second declaration.
//
// Every fetch inside the AO loop is explicit (tex2Dlod), because an implicit
// gradient inside a loop with a break is not legal on this profile.
//
// Compile from this directory, one entry point at a time:
//   fxc /T ps_3_0 /E Depth      /Fo obj/coralao_Depth_PS.cso      coralao_PS.hlsl
//   fxc /T ps_3_0 /E DepthClip  /Fo obj/coralao_DepthClip_PS.cso  coralao_PS.hlsl
//   fxc /T ps_3_0 /E AO         /Fo obj/coralao_AO_PS.cso         coralao_PS.hlsl
//   fxc /T ps_3_0 /E Blur       /Fo obj/coralao_Blur_PS.cso       coralao_PS.hlsl
//   fxc /T ps_3_0 /E Composite  /Fo obj/coralao_Composite_PS.cso  coralao_PS.hlsl
// then wrap each .cso in a byte array the way makeinc_hlsl.sh does it; or let
// `python make_incs.py --hlsl` do all of it, which is what the build expects.
// The arrays land in obj/ and the module includes them from there.

// s0: the buffer this pass reads - the depth prepass in AO, the raw AO in Blur,
//     the blurred AO in Composite.
// s1: the pass's second input - the four by four noise tile in AO, the depth
//     prepass in Blur. The blur needs the depths of the taps it averages, and
//     reading them from s0 would mean reading the AO it is trying to weight.
sampler2D src : register(s0);
sampler2D secondSrc : register(s1);

// AO:    xy = tan(half field of view), z = the prepass range in metres
// Blur:  z = the prepass range in metres
float4 aoProjection : register(c0);

// AO:    x = radius in metres, y = depth bias in metres, z = samples,
//        w = noise tiles across the frame
// Blur:  x = 1, y = 1 / metres a tap may differ and still average
float4 aoParams : register(c1);

// xy = one texel of the half resolution buffer, zw = its size
float4 aoTexel : register(c2);

// The hemisphere kernel, tangent space, z towards the normal and already
// scaled by the sample's distance from the centre.
float4 kernel[32] : register(c4);

#define DEPTH_STEPS 65535.0

float4 Sample(float2 uv)
{
	return tex2Dlod(src, float4(uv, 0.0, 0.0));
}

float DecodeDepth(float2 packed)
{
	float hi = floor(packed.x * 255.0 + 0.5);
	float lo = floor(packed.y * 255.0 + 0.5);
	return (hi * 256.0 + lo) / DEPTH_STEPS;
}

float4 EncodeDepth(float d)
{
	float v = floor(saturate(d) * DEPTH_STEPS + 0.5);
	float hi = floor(v / 256.0);
	float lo = v - hi * 256.0;
	return float4(hi / 255.0, lo / 255.0, 0.0, 1.0);
}

// The camera distance of the surface at this pixel, in metres.
float DistanceAt(float2 uv)
{
	return DecodeDepth(Sample(uv).xy) * aoProjection.z;
}

// The same decode over the blur's own depth input, which is s1 there.
float BlurDepthAt(float2 uv)
{
	return DecodeDepth(tex2Dlod(secondSrc, float4(uv, 0.0, 0.0)).xy) * aoProjection.z;
}

// The prepass wrote 1 for open pixels, so anything that close to the far plane
// is background and takes no part in the occlusion.
bool IsBackground(float2 uv)
{
	return DecodeDepth(Sample(uv).xy) > 0.998;
}

// View space position of a pixel, z forward, in metres: the projection is the
// camera's own, so the two tangents are all that is needed.
float3 ViewPosition(float2 uv, float distance)
{
	float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
	return float3(ndc.x * distance * aoProjection.x,
	              ndc.y * distance * aoProjection.y,
	              distance);
}

float2 ProjectToUV(float3 p)
{
	return float2(p.x / (p.z * aoProjection.x) * 0.5 + 0.5,
	              0.5 - p.y / (p.z * aoProjection.y) * 0.5);
}

float4 Depth(float depth : TEXCOORD0) : COLOR0
{
	return EncodeDepth(depth);
}

float4 DepthClip(float depth : TEXCOORD0, float2 uv : TEXCOORD1) : COLOR0
{
	clip(Sample(uv).a - 0.3);
	return EncodeDepth(depth);
}

float4 AO(float2 uv : TEXCOORD0) : COLOR0
{
	if(IsBackground(uv))
		return float4(1.0, 1.0, 1.0, 1.0);

	float distance = DistanceAt(uv);
	float3 P = ViewPosition(uv, distance);

	// The derivatives of the view position are the surface's own tangent
	// frame; the cross product points back at the camera, which is where the
	// hemisphere has to open.
	float3 dpx = ddx(P);
	float3 dpy = ddy(P);
	float3 N = cross(dpx, dpy);
	float len = length(N);
	if(len < 1e-6)
		return float4(1.0, 1.0, 1.0, 1.0);
	N /= len;
	/*
	 * A derivative normal has no side, so it is turned towards the eye - the same
	 * test the shading side uses. Testing the normal's view-space z instead looks
	 * right and is not: a ground plane seen from above has almost no z in its
	 * normal, so the sign that came out was the winding's, and a normal pointing
	 * into the ground puts the entire hemisphere inside the surface. Every tap
	 * then reads as occluded, which is a black near field and nothing else.
	 */
	float3 toEye = normalize(-P);
	if(dot(N, toEye) < 0.0)
		N = -N;

	// A random tangent plane per pixel, four by four texels of noise repeated
	// over the frame. Without it the kernel's banding is what the eye sees.
	float4 noise = tex2Dlod(secondSrc, float4(uv * aoParams.w, 0.0, 0.0));
	float3 rnd = noise.xyz * 2.0 - 1.0;
	float3 T = rnd - N * dot(rnd, N);
	float tlen = length(T);
	T = tlen > 1e-4 ? T / tlen : float3(1.0, 0.0, 0.0);
	float3 B = cross(N, T);

	float radius = aoParams.x;
	float bias = aoParams.y;
	float count = max(aoParams.z, 1.0);
	/*
	 * A hemisphere wider than the pixel's own distance reaches past the frame and
	 * into geometry that is not in front of it. At the bottom of a frame, where
	 * the ground is a metre away and the horizon is not in view, that made every
	 * tap read as occluded and the whole near field went to black. Clamping the
	 * radius by the distance keeps the near field behaving like the far field.
	 */
	radius = min(radius, distance*0.5);
	float occlusion = 0.0;
	float taken = 0.0;

	[loop] for(int i = 0; i < 32; i++){
		if((float)i >= count)
			break;
		float3 s = kernel[i].xyz;
		float3 sp = P + float3(s.x * T.x + s.y * B.x + s.z * N.x,
		                       s.x * T.y + s.y * B.y + s.z * N.y,
		                       s.x * T.z + s.y * B.z + s.z * N.z) * radius;
		if(sp.z <= 0.05)
			continue;
		float2 suv = ProjectToUV(sp);
		// A tap that falls off the frame is not evidence of occlusion: the depth
		// buffer says nothing about it. Counting it as open sky is what keeps the
		// bottom of a frame - where half the hemisphere is off screen - from
		// reading as a solid block of contact. The divisor below is the whole
		// kernel for the same reason.
		if(suv.x < 0.0 || suv.x > 1.0 || suv.y < 0.0 || suv.y > 1.0)
			continue;

		float sd = DistanceAt(suv);
		taken += 1.0;
		// The stored surface is between the sample and the camera: this tap is
		// inside something. The range check keeps a wall metres behind the
		// receiver out of a contact that is the size of the radius.
		float behind = sp.z - sd;
		float range = saturate(radius / max(abs(distance - sd), 1e-3));
		if(behind > bias)
			occlusion += range;
	}

	float ao = 1.0 - occlusion / count;
	return float4(ao, ao, ao, 1.0);
}

float4 Blur(float2 uv : TEXCOORD0) : COLOR0
{
	float centre = BlurDepthAt(uv);
	float tolerance = aoParams.y;
	float total = 0.0;
	float acc = 0.0;
	// A five by five box with a depth weight, so the edge of a car does not
	// smear its occlusion onto the road behind it.
	for(int y = -2; y <= 2; y++){
		for(int x = -2; x <= 2; x++){
			float2 o = float2(x, y) * aoTexel.xy;
			float d = BlurDepthAt(uv + o);
			float w = exp(-abs(d - centre) * tolerance) /
			          (1.0 + abs(x) + abs(y));
			acc += Sample(uv + o).r * w;
			total += w;
		}
	}
	float ao = acc / max(total, 1e-4);
	return float4(ao, ao, ao, 1.0);
}

float4 Composite(float2 uv : TEXCOORD0) : COLOR0
{
	float ao = Sample(uv).r;
	if(aoProjection.y > 0.5)
		return float4(ao, ao, ao, 1.0);
	float m = lerp(1.0, ao, saturate(aoProjection.x));
	return float4(m, m, m, 1.0);
}
