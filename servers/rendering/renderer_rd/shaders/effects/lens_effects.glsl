/* clang-format off */
#[vertex]

#version 450

#VERSION_DEFINES

layout(location = 0) out vec2 uv_interp;
/* clang-format on */

void main() {
	vec2 base_arr[3] = vec2[](vec2(-1.0, -1.0), vec2(-1.0, 3.0), vec2(3.0, -1.0));
	gl_Position = vec4(base_arr[gl_VertexIndex], 0.0, 1.0);
	uv_interp = clamp(gl_Position.xy, vec2(0.0, 0.0), vec2(1.0, 1.0)) * 2.0; // saturate(x) * 2.0
}

/* clang-format off */
#[fragment]

#version 450

#VERSION_DEFINES

layout(location = 0) in vec2 uv_interp;
/* clang-format on */

// Lens effects on the finished picture: chromatic aberration, vignette and film grain.
// They run after tonemapping, antialiasing and upscaling, so that the grain is not scaled or sharpened.

#define FLAG_LINEAR_OUTPUT (1 << 0)

layout(push_constant, std430) uniform Params {
	float vignette_intensity;
	float vignette_start;
	float chromatic_aberration;
	float film_grain;

	float grain_seed;
	uint flags;
	float pad[2];
}
params;

layout(set = 0, binding = 0) uniform sampler2D source_color;

layout(location = 0) out vec4 frag_color;

vec3 linear_to_srgb(vec3 p_color) {
	// The sign is kept so that negative values of an HDR target survive.
	vec3 a = abs(p_color);
	return sign(p_color) * mix(1.055 * pow(a, vec3(1.0 / 2.4)) - 0.055, 12.92 * a, lessThan(a, vec3(0.0031308)));
}

vec3 srgb_to_linear(vec3 p_color) {
	vec3 a = abs(p_color);
	return sign(p_color) * mix(pow((a + 0.055) / 1.055, vec3(2.4)), a / 12.92, lessThan(a, vec3(0.04045)));
}

// A value from 0.0 to 1.0 that differs for every pixel and seed.
float hash(vec2 p_pos, float p_seed) {
	vec3 p = fract(vec3(p_pos.xyx) * 0.1031 + p_seed * 0.071);
	p += dot(p, p.yzx + 33.33);
	return fract((p.x + p.y) * p.z);
}

void main() {
	vec2 uv = uv_interp;
	// From the center of the picture: (0, 0) there, length 1.0 in the corners.
	vec2 from_center = (uv - 0.5) * 2.0;
	float corner_distance = length(from_center) * 0.70710678;

	vec4 color = textureLod(source_color, uv, 0.0);

	if (params.chromatic_aberration > 0.0) {
		// Red and blue are magnified differently, more so towards the corners.
		// At full strength the shift in the corners is 1.5% of the picture.
		vec2 shift = (uv - 0.5) * (corner_distance * corner_distance) * params.chromatic_aberration * 0.03;
		color.r = textureLod(source_color, uv - shift, 0.0).r;
		color.b = textureLod(source_color, uv + shift, 0.0).b;
	}

	bool linear_output = bool(params.flags & FLAG_LINEAR_OUTPUT);

	if (params.vignette_intensity > 0.0) {
		// Less light reaches the corners. This is done on linear values, as it is a loss of light.
		// The distance is relative to the picture, so the vignette follows the shape of the frame.
		float darkening = smoothstep(params.vignette_start, 1.0, corner_distance) * params.vignette_intensity;
		vec3 linear = linear_output ? color.rgb : srgb_to_linear(color.rgb);
		linear *= 1.0 - darkening;
		color.rgb = linear_output ? linear : linear_to_srgb(linear);
	}

	if (params.film_grain > 0.0) {
		// The grain is added to the encoded values, where equal steps look equally strong.
		// Two values are subtracted, which gives more small deviations than large ones.
		vec2 pos = gl_FragCoord.xy;
		float noise = hash(pos, params.grain_seed) - hash(pos + vec2(37.0, 17.0), params.grain_seed + 1.0);
		vec3 encoded = linear_output ? linear_to_srgb(color.rgb) : color.rgb;
		// Less grain in the brightest and the darkest parts, as on film.
		float luma = clamp(dot(encoded, vec3(0.2126, 0.7152, 0.0722)), 0.0, 1.0);
		float response = 1.0 - (2.0 * luma - 1.0) * (2.0 * luma - 1.0) * 0.6;
		encoded += noise * params.film_grain * 0.15 * response;
		color.rgb = linear_output ? srgb_to_linear(encoded) : encoded;
	}

	frag_color = color;
}
