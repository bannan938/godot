#[compute]

#version 450

#VERSION_DEFINES

// Removes the noise that is left in raytraced soft shadows, and the steps on the edges of hard ones, without
// blurring over the edges of surfaces.
// It runs twice, first along X and then along Y. The second run writes the shadow mask that the scene shader reads.
// 8 bits are enough between the runs, as the mask has no more.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// The visibility of each light, 1 where the surface is lit.
layout(set = 0, binding = 0) uniform sampler2D source_visibility;
layout(set = 0, binding = 1) uniform sampler2D source_depth;

layout(rgba8, set = 1, binding = 0) uniform restrict writeonly image2D dest_image;

layout(push_constant, std430) uniform Params {
	ivec2 screen_size;
	ivec2 axis;

	vec4 soft; // 1 for the lights whose shadows are soft. The others only get their edges smoothed.
	vec4 depth_params;
}
params;

const float soft_kernel[4] = float[4](0.2160, 0.1907, 0.1311, 0.0702);
const float hard_kernel[4] = float[4](0.5, 0.25, 0.0, 0.0);

// The distance along the view, or a negative value where there is no surface.
float view_depth(ivec2 p_pos) {
	float depth = texelFetch(source_depth, p_pos, 0).r;
	if (depth <= 0.0) {
		return -1.0;
	}
	return -(params.depth_params.x * depth + params.depth_params.y) / (params.depth_params.z * depth + params.depth_params.w);
}

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pos, params.screen_size))) { //too large, do nothing
		return;
	}

	vec4 visibility = texelFetch(source_visibility, pos, 0);
	float center_depth = view_depth(pos);

	if (center_depth >= 0.0) {
		float inv_depth_tolerance = 1.0 / (0.02 + 0.02 * center_depth);
		int radius = params.soft == vec4(0.0) ? 1 : 3;

		vec4 weight_sum = mix(vec4(hard_kernel[0]), vec4(soft_kernel[0]), params.soft);
		vec4 sum = visibility * weight_sum;
		for (int i = -radius; i <= radius; i++) {
			if (i == 0) {
				continue;
			}
			ivec2 tap = pos + params.axis * i;
			if (any(lessThan(tap, ivec2(0))) || any(greaterThanEqual(tap, params.screen_size))) {
				continue;
			}
			float tap_depth = view_depth(tap);
			if (tap_depth < 0.0) {
				continue;
			}
			vec4 weight = mix(vec4(hard_kernel[abs(i)]), vec4(soft_kernel[abs(i)]), params.soft) * max(1.0 - abs(tap_depth - center_depth) * inv_depth_tolerance, 0.0);
			sum += texelFetch(source_visibility, tap, 0) * weight;
			weight_sum += weight;
		}
		visibility = sum / weight_sum;
	}

	imageStore(dest_image, pos, visibility);
}
