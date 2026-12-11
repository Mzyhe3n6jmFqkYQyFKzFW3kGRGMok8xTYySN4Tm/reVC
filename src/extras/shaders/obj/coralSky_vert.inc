const char *coralSky_vert_src =
    "// The sky pass: one triangle that covers the screen. No attributes and no\n"
    "// matrices - the fragment stage turns the screen position into a direction with\n"
    "// the camera axes Coral gives it.\n"
    "out vec2 v_ndc;\n"
    "void\n"
    "main(void)\n"
    "{\n"
    "	vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
    "	v_ndc = p*2.0 - 1.0;\n"
    "	gl_Position = vec4(v_ndc, 0.0, 1.0);\n"
    "}\n";
