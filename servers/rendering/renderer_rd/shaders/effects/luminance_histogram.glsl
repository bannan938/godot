#[compute]

#version 450

#VERSION_DEFINES

// Auto exposure from a histogram of the picture's luminance.
// https://www.alextardif.com/HistogramLuminance.html
// https://bruop.github.io/exposure/

#define BLOCK_SIZE 16
#define BIN_COUNT (BLOCK_SIZE * BLOCK_SIZE)

#ifdef HISTOGRAM_PASS
layout(local_size_x = BLOCK_SIZE, local_size_y = BLOCK_SIZE, local_size_z = 1) in;
#else
layout(local_size_x = 1, local_size_y = 1, local_size_z = 1) in;
#endif

layout(push_constant, std430) uniform Params {
	ivec2 source_size;
	float min_log_luminance;
	float log_luminance_range;
	float exposure_adjust;
	float low_fraction;
	float high_fraction;
	float pad;
}
params;

// The picture in the histogram pass, the previous luminance (one pixel) in the average pass.
layout(set = 0, binding = 0) uniform sampler2D source_texture;

layout(set = 1, binding = 0) restrict buffer HistogramBuffer {
	uint data[BIN_COUNT];
}
histogram;

#ifdef HISTOGRAM_PASS

shared uint histogram_shared[BIN_COUNT];

uint color_to_bin(vec3 p_color) {
	// Rec. 709 luminance weights.
	float luminance = dot(p_color, vec3(0.2126, 0.7152, 0.0722));

	// Avoid taking the logarithm of zero. Bin 0 holds the pixels that are black.
	if (luminance < 0.005) {
		return 0;
	}

	// The luminance as a value from 0.0 (the minimum) to 1.0 (the maximum), in stops.
	float log_luminance = clamp((log2(luminance) - params.min_log_luminance) / params.log_luminance_range, 0.0, 1.0);

	// Map it to the bins 1 to 255.
	return uint(log_luminance * 254.0 + 1.0);
}

void main() {
	histogram_shared[gl_LocalInvocationIndex] = 0;

	groupMemoryBarrier();
	barrier();

	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (all(lessThan(pos, params.source_size))) {
		vec3 color = texelFetch(source_texture, pos, 0).rgb;
		atomicAdd(histogram_shared[color_to_bin(color)], 1);
	}

	groupMemoryBarrier();
	barrier();

	if (histogram_shared[gl_LocalInvocationIndex] != 0) {
		atomicAdd(histogram.data[gl_LocalInvocationIndex], histogram_shared[gl_LocalInvocationIndex]);
	}
}

#else

layout(r32f, set = 2, binding = 0) uniform restrict writeonly image2D dest_luminance;

void main() {
	// Black pixels (bin 0) are left out, as they say nothing about the light in the scene.
	float total = 0.0;
	for (uint i = 1; i < BIN_COUNT; i++) {
		total += float(histogram.data[i]);
	}

	// Average the bins between the low and the high fraction of the pixels, sorted by luminance.
	// The darkest and the brightest pixels outside of them do not count.
	float low = total * params.low_fraction;
	float high = total * params.high_fraction;
	float below = 0.0;
	float weighted_sum = 0.0;
	float weight = 0.0;
	for (uint i = 1; i < BIN_COUNT; i++) {
		float count = float(histogram.data[i]);
		float used = max(min(below + count, high) - max(below, low), 0.0);
		weighted_sum += used * float(i);
		weight += used;
		below += count;
	}

	// Clear the histogram for the next frame.
	for (uint i = 0; i < BIN_COUNT; i++) {
		histogram.data[i] = 0;
	}

	// A picture that is all black is metered as the minimum.
	float average_bin = weight > 0.0 ? weighted_sum / weight : 1.0;
	float luminance = exp2(((average_bin - 1.0) / 254.0) * params.log_luminance_range + params.min_log_luminance);

	// Move from the previous luminance towards the new one, to prevent sudden shifts in the exposure.
	float prev_luminance = texelFetch(source_texture, ivec2(0, 0), 0).r;
	luminance = prev_luminance + (luminance - prev_luminance) * params.exposure_adjust;

	imageStore(dest_luminance, ivec2(0, 0), vec4(luminance));
}

#endif
