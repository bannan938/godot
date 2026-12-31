#[vertex]

#version 450

#VERSION_DEFINES

void main() {
	vec2 base_arr[3] = vec2[](vec2(-1.0, -1.0), vec2(-1.0, 3.0), vec2(3.0, -1.0));
	gl_Position = vec4(base_arr[gl_VertexIndex], 0.0, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

layout(set = 0, binding = 0) uniform sampler2D source_accum;
layout(set = 0, binding = 1) uniform sampler2D source_revealage;

layout(location = 0) out vec4 frag_color;

// Composites weighted blended order-independent transparency (McGuire and Bavoil 2013) with premultiplied alpha.
void main() {
	ivec2 pos = ivec2(gl_FragCoord.xy);
	float revealage = texelFetch(source_revealage, pos, 0).r;
	if (revealage >= 1.0) {
		discard;
	}

	vec4 accum = texelFetch(source_accum, pos, 0);
	if (any(isinf(accum.rgb))) {
		// Too bright for the format.
		accum.rgb = vec3(accum.a);
	}
	vec3 average_color = accum.rgb / max(accum.a, 1e-5);
	frag_color = vec4(average_color * (1.0 - revealage), 1.0 - revealage);
}
