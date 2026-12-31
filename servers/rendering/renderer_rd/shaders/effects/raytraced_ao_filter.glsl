#[compute]

#version 450

#VERSION_DEFINES

// Removes the noise that is left in raytraced ambient occlusion, without blurring over the edges of surfaces.
// It runs twice, first along X and then along Y. The second run writes the final ambient occlusion.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// r: visibility, g: distance to the camera (negative: no surface).
layout(set = 0, binding = 0) uniform sampler2D source_visibility;
layout(set = 0, binding = 1) uniform sampler2D source_normal_roughness;

#ifdef MODE_FINAL
layout(r8, set = 1, binding = 0) uniform restrict writeonly image2D dest_image;
#else
layout(rg16f, set = 1, binding = 0) uniform restrict writeonly image2D dest_image;
#endif

layout(push_constant, std430) uniform Params {
	ivec2 screen_size;
	ivec2 axis;

	float intensity;
	float power;
	float pad0;
	float pad1;
}
params;

const float kernel[4] = float[4](0.2160, 0.1907, 0.1311, 0.0702);

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pos, params.screen_size))) { //too large, do nothing
		return;
	}

	vec2 center = texelFetch(source_visibility, pos, 0).rg;
	float visibility = center.r;

	if (center.g >= 0.0) {
		vec3 normal = normalize(texelFetch(source_normal_roughness, pos, 0).xyz * 2.0 - 1.0);
		float inv_distance_tolerance = 1.0 / (0.02 + 0.02 * center.g);

		float sum = center.r * kernel[0];
		float weight_sum = kernel[0];
		for (int i = -3; i <= 3; i++) {
			if (i == 0) {
				continue;
			}
			ivec2 tap = pos + params.axis * i;
			if (any(lessThan(tap, ivec2(0))) || any(greaterThanEqual(tap, params.screen_size))) {
				continue;
			}
			vec2 tap_value = texelFetch(source_visibility, tap, 0).rg;
			if (tap_value.g < 0.0) {
				continue;
			}
			vec3 tap_normal = normalize(texelFetch(source_normal_roughness, tap, 0).xyz * 2.0 - 1.0);
			float normal_weight = max(dot(normal, tap_normal), 0.0);
			normal_weight *= normal_weight;
			normal_weight *= normal_weight;
			normal_weight *= normal_weight;
			float distance_weight = max(1.0 - abs(tap_value.g - center.g) * inv_distance_tolerance, 0.0);
			float weight = kernel[abs(i)] * normal_weight * distance_weight;
			sum += tap_value.r * weight;
			weight_sum += weight;
		}
		visibility = sum / weight_sum;
	}

#ifdef MODE_FINAL
	// 0 is fully occluded, 1 is fully lit.
	float occlusion = clamp(1.0 - params.intensity * (1.0 - visibility), 0.0, 1.0);
	imageStore(dest_image, pos, vec4(pow(occlusion, params.power)));
#else
	imageStore(dest_image, pos, vec4(visibility, center.g, 0.0, 0.0));
#endif
}
