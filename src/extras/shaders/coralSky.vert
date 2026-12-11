// The sky pass: one triangle that covers the screen. No attributes and no
// matrices - the fragment stage turns the screen position into a direction with
// the camera axes Coral gives it.
out vec2 v_ndc;

void
main(void)
{
	vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
	v_ndc = p*2.0 - 1.0;
	gl_Position = vec4(v_ndc, 0.0, 1.0);
}
