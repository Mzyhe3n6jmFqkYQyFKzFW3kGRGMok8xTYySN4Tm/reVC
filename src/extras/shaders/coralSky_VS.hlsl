// The sky pass's vertex shader: one triangle that covers the screen, in clip
// space. It takes no matrices - the fragment stage turns the screen position
// into a direction with the camera's own axes, so the sky cannot drift from the
// camera the world is drawn with.
struct VS_in
{
	float4 Position		: POSITION;
};

struct VS_out
{
	float4 Position		: POSITION;
	float2 Ndc			: TEXCOORD0;
};

VS_out main(in VS_in input)
{
	VS_out output;
	output.Position = input.Position;
	output.Ndc = input.Position.xy;
	return output;
}
