#[compute]

#version 460

#VERSION_DEFINES

#extension GL_EXT_ray_query : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

// Shadows of directional lights from hardware raytracing.
// Each pixel sends rays from its surface towards each light. A light with a size gets rays to random points on its
// disc, and the result is blended with the result of earlier frames, which is found by reprojecting the surface with
// the previous camera. A light without a size needs one ray and no history. If no light has a size, MODE_HARD
// writes the mask that the scene shader reads directly.
//
// The soft shadows follow the idea of "Ray Traced Shadows: Maintaining Real-Time Frame Rates" by Boksansky, Wimmer
// and Bittner (Ray Tracing Gems, 2019).

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#define MAX_LIGHTS 4

// Instances that cast shadows have this bit in their mask.
#define CULL_MASK_SHADOW_CASTERS 0x02 // RendererSceneRender::RAYTRACING_INSTANCE_MASK_SHADOW_CASTER

// What rayQueryGetIntersectionFrontFaceEXT() gives where a ray leaves a closed mesh.
#define RAY_LEAVES_THROUGH_FRONT_FACE false

layout(set = 0, binding = 0) uniform accelerationStructureEXT tlas;
layout(set = 0, binding = 1) uniform sampler2D source_depth;
#ifdef MODE_HARD
layout(rgba8, set = 0, binding = 4) uniform restrict writeonly image2D dest_image;
#else
// The visibility of each light, 1 where the surface is lit.
layout(set = 0, binding = 2) uniform sampler2D source_history;
// r: distance to the camera (negative: no surface), g: number of frames in the history.
layout(set = 0, binding = 3) uniform sampler2D source_history_surface;
layout(rgba16f, set = 0, binding = 4) uniform restrict writeonly image2D dest_image;
layout(rg16f, set = 0, binding = 5) uniform restrict writeonly image2D dest_surface;
#endif

struct LightParams {
	vec3 direction; // Towards the light.
	float cone_radius;

	float max_distance;
	float ray_length;
	float pad0;
	float pad1;
};

layout(set = 0, binding = 6, std140) uniform Params {
	mat4 inv_projection;
	mat4 view_to_world;
	mat4 prev_world_to_clip;

	vec3 prev_camera_position;
	float history_max;

	ivec2 screen_size;
	int ray_count;
	uint frame;

	uint light_count;
	bool orthogonal;
	uint pad0;
	uint pad1;

	LightParams lights[MAX_LIGHTS];
}
params;

#include "../raytracing_alpha_inc.glsl"

#define M_TAU 6.28318530718

vec3 view_position(ivec2 p_pos, float p_depth) {
	vec2 uv = (vec2(p_pos) + 0.5) / vec2(params.screen_size);
	vec4 view = params.inv_projection * vec4(uv * 2.0 - 1.0, p_depth, 1.0);
	return view.xyz / view.w;
}

float raw_depth(ivec2 p_pos) {
	return texelFetch(source_depth, clamp(p_pos, ivec2(0), params.screen_size - 1), 0).r;
}

uint hash(uint p_x) {
	p_x ^= p_x >> 16;
	p_x *= 0x7feb352dU;
	p_x ^= p_x >> 15;
	p_x *= 0x846ca68bU;
	p_x ^= p_x >> 16;
	return p_x;
}

// Returns 1 if nothing is between the origin and the light, otherwise 0.
float trace_visibility(vec3 p_origin, vec3 p_direction, float p_length) {
	rayQueryEXT ray_query;
	rayQueryInitializeEXT(ray_query, tlas, RAYTRACING_ALPHA_RAY_FLAGS | gl_RayFlagsTerminateOnFirstHitEXT, CULL_MASK_SHADOW_CASTERS, p_origin, 0.0, p_direction, p_length);
	while (rayQueryProceedEXT(ray_query)) {
		// Only surfaces that are not opaque come here. They cast a shadow where their material is solid.
		if (ray_candidate_is_solid(ray_query)) {
			rayQueryConfirmIntersectionEXT(ray_query);
		}
	}
	return rayQueryGetIntersectionTypeEXT(ray_query, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
}

// The same for a ray that starts just inside a closed object, and that may leave the object once.
// A smooth mesh is lit by its interpolated normals a little beyond the line where its triangles turn away from
// the light. If those triangles were in the shadow of the mesh itself, that line would show every triangle.
float trace_visibility_from_inside(vec3 p_origin, vec3 p_direction, float p_length, float p_offset) {
	rayQueryEXT ray_query;
	rayQueryInitializeEXT(ray_query, tlas, RAYTRACING_ALPHA_RAY_FLAGS, CULL_MASK_SHADOW_CASTERS, p_origin, 0.0, p_direction, p_length);
	while (rayQueryProceedEXT(ray_query)) {
		if (ray_candidate_is_solid(ray_query)) {
			rayQueryConfirmIntersectionEXT(ray_query);
		}
	}
	if (rayQueryGetIntersectionTypeEXT(ray_query, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
		return 1.0;
	}
	if (rayQueryGetIntersectionFrontFaceEXT(ray_query, true) == RAY_LEAVES_THROUGH_FRONT_FACE) {
		// The ray went into another object.
		return 0.0;
	}
	float t = rayQueryGetIntersectionTEXT(ray_query, true) + p_offset;
	return t < p_length ? trace_visibility(p_origin + p_direction * t, p_direction, p_length - t) : 1.0;
}

float trace_light(vec3 p_origin, vec3 p_direction, float p_length, bool p_from_inside, float p_offset) {
	if (p_from_inside) {
		return trace_visibility_from_inside(p_origin, p_direction, p_length, p_offset);
	}
	return trace_visibility(p_origin, p_direction, p_length);
}

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pos, params.screen_size))) { //too large, do nothing
		return;
	}

	float depth = texelFetch(source_depth, pos, 0).r;
	if (depth <= 0.0) {
		// Sky.
		imageStore(dest_image, pos, vec4(1.0));
#ifndef MODE_HARD
		imageStore(dest_surface, pos, vec4(-1.0, 0.0, 0.0, 0.0));
#endif
		return;
	}

	vec3 view_pos = view_position(pos, depth);
	float view_distance = length(view_pos);

	// The normal of the geometry, from the depth buffer. On each axis the two pixels on one side of this one are
	// used, on the side where they lie on a line with it. The depth buffer is linear on the screen for a flat surface,
	// so this side is the one that is on the same surface. Near an edge, a normal mixed from two surfaces would
	// move the start of the rays into the object.
	float depth_left = raw_depth(pos + ivec2(-1, 0));
	float depth_right = raw_depth(pos + ivec2(1, 0));
	float depth_up = raw_depth(pos + ivec2(0, -1));
	float depth_down = raw_depth(pos + ivec2(0, 1));
	bool use_left = abs(2.0 * depth_left - raw_depth(pos + ivec2(-2, 0)) - depth) < abs(2.0 * depth_right - raw_depth(pos + ivec2(2, 0)) - depth);
	bool use_up = abs(2.0 * depth_up - raw_depth(pos + ivec2(0, -2)) - depth) < abs(2.0 * depth_down - raw_depth(pos + ivec2(0, 2)) - depth);
	vec3 dx = use_left ? view_pos - view_position(pos + ivec2(-1, 0), depth_left) : view_position(pos + ivec2(1, 0), depth_right) - view_pos;
	vec3 dy = use_up ? view_pos - view_position(pos + ivec2(0, -1), depth_up) : view_position(pos + ivec2(0, 1), depth_down) - view_pos;
	vec3 geometry_normal_view = normalize(cross(dy, dx));
	// The normal points to the camera. With an orthogonal camera all pixels look along the same direction.
	if (dot(geometry_normal_view, params.orthogonal ? vec3(0.0, 0.0, -1.0) : view_pos) > 0.0) {
		geometry_normal_view = -geometry_normal_view;
	}

	vec3 world_pos = (params.view_to_world * vec4(view_pos, 1.0)).xyz;
	vec3 geometry_normal = mat3(params.view_to_world) * geometry_normal_view;

#ifndef MODE_HARD
	// History.
	vec4 history_visibility = vec4(0.0);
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
				vec2 history_surface = texelFetch(source_history_surface, tap, 0).rg;
				if (history_surface.r < 0.0 || abs(history_surface.r - expected_distance) > tolerance) {
					continue;
				}
				float weight = ((i & 1) == 1 ? f.x : 1.0 - f.x) * ((i >> 1) == 1 ? f.y : 1.0 - f.y);
				history_visibility += texelFetch(source_history, tap, 0) * weight;
				history_length += history_surface.g * weight;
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
	int soft_ray_count = history_length < 0.5 ? params.ray_count * 4 : params.ray_count;
	history_length = min(history_length + 1.0, max(params.history_max, 1.0));
	float history_per_light[MAX_LIGHTS] = float[MAX_LIGHTS](history_visibility.r, history_visibility.g, history_visibility.b, history_visibility.a);
#endif

	// The rays start a little away from the surface. The distance grows with the distance to the camera, as the
	// precision of the depth buffer falls and meshes are drawn with less detail than the acceleration structure has.
	float origin_offset = 0.005 + 0.002 * view_distance;

	uint seed = hash(uint(pos.x) + uint(pos.y) * 8192U + params.frame * 67108864U);
	float visibility[MAX_LIGHTS] = float[MAX_LIGHTS](1.0, 1.0, 1.0, 1.0);
	for (uint i = 0; i < params.light_count; i++) {
		// Shadows end at the same distance as those of the shadow cascades, where the scene shader fades them out.
		if (-view_pos.z > params.lights[i].max_distance) {
			continue;
		}

		vec3 light_direction = params.lights[i].direction;
		// A surface that faces away from the light starts its rays on its far side. If it is the back of a solid
		// object the rays hit the front of the object, and a thin surface with light coming through it stays lit.
		float facing = dot(geometry_normal, light_direction);
		vec3 origin = world_pos + geometry_normal * (facing < 0.0 ? -origin_offset : origin_offset);
		// Interpolated normals differ this much from those of the triangles only on very coarse meshes.
		bool from_inside = facing < 0.0 && facing > -0.5;

		if (params.lights[i].cone_radius <= 0.0) {
			visibility[i] = trace_light(origin, light_direction, params.lights[i].ray_length, from_inside, origin_offset);
			continue;
		}

#ifndef MODE_HARD
		vec3 tangent = normalize(cross(abs(light_direction.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), light_direction));
		vec3 bitangent = cross(light_direction, tangent);
		float lit = 0.0;
		for (int j = 0; j < soft_ray_count; j++) {
			seed = hash(seed);
			vec2 u = vec2(float(seed & 0xFFFFU), float(seed >> 16)) / 65536.0;
			// A random point on the disc of the light.
			float r = sqrt(u.x) * params.lights[i].cone_radius;
			float phi = M_TAU * u.y;
			vec3 direction = normalize(light_direction + (tangent * cos(phi) + bitangent * sin(phi)) * r);
			lit += trace_light(origin, direction, params.lights[i].ray_length, from_inside, origin_offset);
		}
		lit /= float(soft_ray_count);

		if (history_length > 1.5) {
			float blend = 1.0 / history_length;
			// A history that is fully lit or fully in shadow is not in a penumbra. If the rays say the opposite
			// then something moved, and the history is left faster, so that shadows don't trail behind objects.
			float history = history_per_light[i];
			if (abs(lit - history) > 0.5 && abs(history - 0.5) > 0.48) {
				blend = max(blend, 0.5);
			}
			lit = mix(history, lit, blend);
		}
		visibility[i] = lit;
#endif
	}

	imageStore(dest_image, pos, vec4(visibility[0], visibility[1], visibility[2], visibility[3]));
#ifndef MODE_HARD
	imageStore(dest_surface, pos, vec4(view_distance, history_length, 0.0, 0.0));
#endif
}
