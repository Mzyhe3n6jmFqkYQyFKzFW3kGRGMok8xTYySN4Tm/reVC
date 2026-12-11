// One vertex shader for everything Coral shades. The lighting is per pixel, so
// this only builds the two things the fragment stage needs: the world position
// on screen (for the derivative normal, the sun and the shadow) and the lit
// vertex colour the engine's own world path would have built.
uniform vec3 u_eye;

VSIN(ATTRIB_POS)	vec3 in_pos;

VSOUT vec3 v_world;
VSOUT vec3 v_normal;
VSOUT vec2 v_tex0;
VSOUT vec2 v_tex1;
VSOUT vec4 v_color;
VSOUT float v_fog;

void
main(void)
{
	vec4 Vertex = u_world * vec4(in_pos, 1.0);
	gl_Position = u_proj * u_view * Vertex;

	v_world = Vertex.xyz;
	// The game's frames carry no non-uniform scale on an atomic, so the world
	// rotation alone is the normal matrix.
	v_normal = mat3(u_world) * in_normal;
	v_tex0 = in_tex0;
	v_tex1 = in_tex1;

	// The vertex colour is only a tint on the albedo now: the fragment stage
	// lights the texture with Coral's sun, sky and lamps. No engine light enters
	// the picture, so the bake is flattened to a colour rather than exposure.
	v_color = in_color;

	v_fog = DoFog(gl_Position.w);
}
