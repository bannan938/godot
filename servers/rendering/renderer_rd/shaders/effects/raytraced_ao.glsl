#[compute]

#version 460

#VERSION_DEFINES

#extension GL_EXT_ray_query : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

// Ambient occlusion from hardware raytracing.
// Each pixel sends a few short rays over the hemisphere of its surface and counts what they hit.
// The result is blended with the result of earlier frames, which is found by reprojecting the surface
// with the previous camera. This keeps the ray count per frame low.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform accelerationStructureEXT tlas;
layout(set = 0, binding = 1) uniform sampler2D source_depth;
layout(set = 0, binding = 2) uniform sampler2D source_normal_roughness;
// r: visibility, g: distance to the camera (negative: no surface), b: number of frames in the history.
layout(set = 0, binding = 3) uniform sampler2D source_history;
layout(rgba16f, set = 0, binding = 4) uniform restrict writeonly image2D dest_image;

layout(set = 0, binding = 5, std140) uniform Params {
	mat4 inv_projection;
	mat4 view_to_world;
	mat4 prev_world_to_clip;

	vec3 prev_camera_position;
	float history_max;

	ivec2 screen_size;
	int ray_count;
	uint frame;

	float radius;
	bool orthogonal;
	float pad0;
	float pad1;
}
params;

#include "../raytracing_alpha_inc.glsl"

#define M_TAU 6.28318530718

// Instances that are drawn in the view, as opposed to those that only cast shadows.
#define INSTANCE_MASK_VISIBLE 0x01

vec3 view_position(ivec2 p_pos, float p_depth) {
	vec2 uv = (vec2(p_pos) + 0.5) / vec2(params.screen_size);
	vec4 view = params.inv_projection * vec4(uv * 2.0 - 1.0, p_depth, 1.0);
	return view.xyz / view.w;
}

vec3 view_position(ivec2 p_pos) {
	return view_position(p_pos, texelFetch(source_depth, clamp(p_pos, ivec2(0), params.screen_size - 1), 0).r);
}

uint hash(uint p_x) {
	p_x ^= p_x >> 16;
	p_x *= 0x7feb352dU;
	p_x ^= p_x >> 15;
	p_x *= 0x846ca68bU;
	p_x ^= p_x >> 16;
	return p_x;
}

// Occlusion of one ray: 1 for a hit at the surface, falling to 0 at the end of the ray.
float trace_occlusion(vec3 p_origin, vec3 p_direction) {
	rayQueryEXT ray_query;
	rayQueryInitializeEXT(ray_query, tlas, RAYTRACING_ALPHA_RAY_FLAGS, INSTANCE_MASK_VISIBLE, p_origin, 0.0, p_direction, params.radius);
	while (rayQueryProceedEXT(ray_query)) {
		if (ray_candidate_is_solid(ray_query)) {
			rayQueryConfirmIntersectionEXT(ray_query);
		}
	}
	if (rayQueryGetIntersectionTypeEXT(ray_query, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
		return 0.0;
	}
	float t = rayQueryGetIntersectionTEXT(ray_query, true) / params.radius;
	return 1.0 - t * t;
}

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pos, params.screen_size))) { //too large, do nothing
		return;
	}

	float depth = texelFetch(source_depth, pos, 0).r;
	if (depth <= 0.0) {
		// Sky.
		imageStore(dest_image, pos, vec4(1.0, -1.0, 0.0, 0.0));
		return;
	}

	vec3 view_pos = view_position(pos, depth);
	float view_distance = length(view_pos);

	// The normal of the geometry, from the depth buffer. For each axis the neighbor that is closer in depth is used,
	// so that the normal doesn't bend at the edges of objects.
	vec3 left = view_position(pos + ivec2(-1, 0)) - view_pos;
	vec3 right = view_position(pos + ivec2(1, 0)) - view_pos;
	vec3 up = view_position(pos + ivec2(0, -1)) - view_pos;
	vec3 down = view_position(pos + ivec2(0, 1)) - view_pos;
	vec3 dx = abs(left.z) < abs(right.z) ? -left : right;
	vec3 dy = abs(up.z) < abs(down.z) ? -up : down;
	vec3 geometry_normal_view = normalize(cross(dy, dx));
	// It faces the camera. With an orthogonal camera all pixels are seen from the same direction.
	if (dot(geometry_normal_view, params.orthogonal ? vec3(0.0, 0.0, -1.0) : view_pos) > 0.0) {
		geometry_normal_view = -geometry_normal_view;
	}

	// The normal used for shading, which includes normal maps.
	vec3 normal_view = normalize(texelFetch(source_normal_roughness, pos, 0).xyz * 2.0 - 1.0);
	if (dot(normal_view, geometry_normal_view) < 0.0) {
		normal_view = geometry_normal_view;
	}

	mat3 view_to_world_basis = mat3(params.view_to_world);
	vec3 world_pos = (params.view_to_world * vec4(view_pos, 1.0)).xyz;
	vec3 normal = view_to_world_basis * normal_view;
	vec3 geometry_normal = view_to_world_basis * geometry_normal_view;

	// History.
	float history_visibility = 0.0;
	float history_length = 0.0;
	{
		vec4 prev_clip = params.prev_world_to_clip * vec4(world_pos, 1.0);
		if (params.history_max > 0.0 && prev_clip.w > 0.0) {
			vec2 prev_pixel = (prev_clip.xy / prev_clip.w * 0.5 + 0.5) * vec2(params.screen_size) - 0.5;
			ivec2 prev_base = ivec2(floor(prev_pixel));
			vec2 f = prev_pixel - vec2(prev_base);
			// The history is only valid where it shows the same surface, which is tested by its distance to the previous camera.
			float expected_distance = distance(world_pos, params.prev_camera_position);
			float tolerance = 0.02 + 0.02 * expected_distance;
			float weight_sum = 0.0;
			for (int i = 0; i < 4; i++) {
				ivec2 tap = prev_base + ivec2(i & 1, i >> 1);
				if (any(lessThan(tap, ivec2(0))) || any(greaterThanEqual(tap, params.screen_size))) {
					continue;
				}
				vec3 history = texelFetch(source_history, tap, 0).rgb;
				if (history.g < 0.0 || abs(history.g - expected_distance) > tolerance) {
					continue;
				}
				float weight = ((i & 1) == 1 ? f.x : 1.0 - f.x) * ((i >> 1) == 1 ? f.y : 1.0 - f.y);
				history_visibility += history.r * weight;
				history_length += history.b * weight;
				weight_sum += weight;
			}
			if (weight_sum > 0.05) {
				history_visibility /= weight_sum;
				history_length /= weight_sum;
			} else {
				history_length = 0.0;
			}
		}
	}

	// Surfaces that just came into view have nothing to blend with, so they get more rays.
	int ray_count = history_length < 0.5 ? params.ray_count * 4 : params.ray_count;

	// The rays start a little above the surface. The distance grows with the distance to the camera, as the
	// precision of the depth buffer falls and meshes are drawn with less detail than the acceleration structure has.
	vec3 origin = world_pos + geometry_normal * (0.005 + 0.002 * view_distance);

	uint seed = hash(uint(pos.x) + uint(pos.y) * 8192U + params.frame * 67108864U);
	float occlusion = 0.0;
	for (int i = 0; i < ray_count; i++) {
		seed = hash(seed);
		vec2 u = vec2(float(seed & 0xFFFFU), float(seed >> 16)) / 65536.0;
		// A point on the unit sphere, moved along the normal, gives a direction with a cosine distribution.
		float z = 1.0 - 2.0 * u.x;
		float r = sqrt(max(0.0, 1.0 - z * z));
		float phi = M_TAU * u.y;
		vec3 direction = normalize(normal + vec3(r * cos(phi), r * sin(phi), z) * 0.999);
		// Normal maps can bend a direction into the surface.
		float into_surface = dot(direction, geometry_normal);
		if (into_surface < 0.0) {
			direction -= 2.0 * into_surface * geometry_normal;
		}
		occlusion += trace_occlusion(origin, direction);
	}
	float visibility = 1.0 - occlusion / float(ray_count);

	history_length = min(history_length + 1.0, params.history_max);
	if (history_length > 1.5) {
		visibility = mix(history_visibility, visibility, 1.0 / history_length);
	} else {
		history_length = 1.0;
	}

	imageStore(dest_image, pos, vec4(visibility, view_distance, history_length, 0.0));
}
