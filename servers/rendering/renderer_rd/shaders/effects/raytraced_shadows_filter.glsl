#[compute]

#version 450

#VERSION_DEFINES

// Removes the noise that is left in raytraced soft shadows, without blurring over the edges of surfaces.
// It runs twice, first along X and then along Y. The second run writes the shadow mask that the scene shader reads.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// The visibility of each light, 1 where the surface is lit.
layout(set = 0, binding = 0) uniform sampler2D source_visibility;
// r: distance to the camera (negative: no surface).
layout(set = 0, binding = 1) uniform sampler2D source_surface;

#ifdef MODE_FINAL
layout(rgba8, set = 1, binding = 0) uniform restrict writeonly image2D dest_image;
#else
layout(rgba16f, set = 1, binding = 0) uniform restrict writeonly image2D dest_image;
#endif

layout(push_constant, std430) uniform Params {
	ivec2 screen_size;
	ivec2 axis;

	vec4 soft; // 1 for the lights whose shadows are soft. The others are not filtered.
}
params;

const float kernel[4] = float[4](0.2160, 0.1907, 0.1311, 0.0702);

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pos, params.screen_size))) { //too large, do nothing
		return;
	}

	vec4 center = texelFetch(source_visibility, pos, 0);
	float center_distance = texelFetch(source_surface, pos, 0).r;
	vec4 visibility = center;

	if (center_distance >= 0.0 && params.soft != vec4(0.0)) {
		float inv_distance_tolerance = 1.0 / (0.02 + 0.02 * center_distance);

		vec4 sum = center * kernel[0];
		float weight_sum = kernel[0];
		for (int i = -3; i <= 3; i++) {
			if (i == 0) {
				continue;
			}
			ivec2 tap = pos + params.axis * i;
			if (any(lessThan(tap, ivec2(0))) || any(greaterThanEqual(tap, params.screen_size))) {
				continue;
			}
			float tap_distance = texelFetch(source_surface, tap, 0).r;
			if (tap_distance < 0.0) {
				continue;
			}
			float weight = kernel[abs(i)] * max(1.0 - abs(tap_distance - center_distance) * inv_distance_tolerance, 0.0);
			sum += texelFetch(source_visibility, tap, 0) * weight;
			weight_sum += weight;
		}
		visibility = mix(center, sum / weight_sum, params.soft);
	}

	imageStore(dest_image, pos, visibility);
}
