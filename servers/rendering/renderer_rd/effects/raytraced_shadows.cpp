/**************************************************************************/
/*  raytraced_shadows.cpp                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "raytraced_shadows.h"

#include "servers/rendering/renderer_rd/renderer_compositor_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererRD;

// More frames give less noise in soft shadows, but the shadows of moving objects follow them later.
static const float HISTORY_MAX_FRAMES = 8.0;

RaytracedShadows::RaytracedShadows(const RaytracingMaterials &p_materials) {
	RD::SamplerState sampler;
	sampler.mag_filter = RD::SAMPLER_FILTER_NEAREST;
	sampler.min_filter = RD::SAMPLER_FILTER_NEAREST;
	sampler.mip_filter = RD::SAMPLER_FILTER_NEAREST;
	sampler.repeat_u = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	sampler.repeat_v = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	sampler.repeat_w = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	nearest_sampler = RD::get_singleton()->sampler_create(sampler);

	const String alpha_defines = p_materials.get_shader_defines();
	trace_shader.initialize({ "", "\n#define MODE_HARD\n", alpha_defines, "\n#define MODE_HARD\n" + alpha_defines });
	trace_shader_version = trace_shader.version_create();
	for (int i = 0; i < TRACE_MODE_MAX; i++) {
		trace_pipelines[i].create_compute_pipeline(trace_shader.version_get_shader(trace_shader_version, i));
	}
	trace_params_buffer = RD::get_singleton()->uniform_buffer_create(sizeof(TraceParams));

	filter_shader.initialize({ "" });
	filter_shader_version = filter_shader.version_create();
	filter_pipeline.create_compute_pipeline(filter_shader.version_get_shader(filter_shader_version, 0));
}

RaytracedShadows::~RaytracedShadows() {
	for (int i = 0; i < TRACE_MODE_MAX; i++) {
		trace_pipelines[i].free();
	}
	filter_pipeline.free();
	trace_shader.version_free(trace_shader_version);
	filter_shader.version_free(filter_shader_version);
	RD::get_singleton()->free_rid(trace_params_buffer);
	RD::get_singleton()->free_rid(nearest_sampler);
}

void RaytracedShadows::process(Ref<RenderSceneBuffersRD> p_render_buffers, History &r_history, RID p_tlas, RaytracingMaterials &p_materials, RID p_depth, const Projection &p_projection, const Transform3D &p_cam_transform, const Light *p_lights, uint32_t p_light_count, int p_ray_count) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	ERR_FAIL_COND(p_light_count == 0 || p_light_count > MAX_LIGHTS);

	const Size2i size = p_render_buffers->get_internal_size();

	// Only lights with a size need the history and the filter, and the textures for them.
	bool soft = false;
	for (uint32_t i = 0; i < p_light_count; i++) {
		soft = soft || p_lights[i].angular_distance > 0.0f;
	}

	const uint32_t usage = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT;
	if (!soft && p_render_buffers->has_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_HISTORY_0)) {
		p_render_buffers->clear_context(RB_SCOPE_RAYTRACED_SHADOWS);
	}
	if (!p_render_buffers->has_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_MASK)) {
		p_render_buffers->create_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_MASK, RD::DATA_FORMAT_R8G8B8A8_UNORM, usage, RD::TEXTURE_SAMPLES_1, size, 1);
		p_render_buffers->create_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_FILTERED, RD::DATA_FORMAT_R8G8B8A8_UNORM, usage, RD::TEXTURE_SAMPLES_1, size, 1);
	}
	// The history of a viewport is lost when its buffers are made again, for example when it is resized.
	if (soft && !p_render_buffers->has_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_HISTORY_0)) {
		p_render_buffers->create_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_HISTORY_0, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage, RD::TEXTURE_SAMPLES_1, size, 1);
		p_render_buffers->create_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_HISTORY_1, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage, RD::TEXTURE_SAMPLES_1, size, 1);
		p_render_buffers->create_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_SURFACE_0, RD::DATA_FORMAT_R16G16_SFLOAT, usage, RD::TEXTURE_SAMPLES_1, size, 1);
		p_render_buffers->create_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_SURFACE_1, RD::DATA_FORMAT_R16G16_SFLOAT, usage, RD::TEXTURE_SAMPLES_1, size, 1);
		r_history.valid = false;
	}
	if (!soft) {
		r_history.valid = false;
	}

	// The history is also lost if the viewport was not drawn with these shadows in the previous frame, or if the lights
	// have changed places in the mask. What moved in the meantime would leave a trail otherwise.
	const uint64_t drawn_frame = RSG::rasterizer->get_frame_number();
	if (drawn_frame - r_history.last_drawn_frame > 1 || r_history.light_count != p_light_count) {
		r_history.valid = false;
	}
	r_history.last_drawn_frame = drawn_frame;
	r_history.light_count = p_light_count;

	RID mask = p_render_buffers->get_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_MASK);
	RID filtered = p_render_buffers->get_texture(RB_SCOPE_RAYTRACED_SHADOWS, RB_TEX_RAYTRACED_SHADOWS_FILTERED);
	RID history, accumulated, history_surface, surface;
	if (soft) {
		const bool flip = r_history.frame & 1;
		history = p_render_buffers->get_texture(RB_SCOPE_RAYTRACED_SHADOWS, flip ? RB_TEX_RAYTRACED_SHADOWS_HISTORY_1 : RB_TEX_RAYTRACED_SHADOWS_HISTORY_0);
		accumulated = p_render_buffers->get_texture(RB_SCOPE_RAYTRACED_SHADOWS, flip ? RB_TEX_RAYTRACED_SHADOWS_HISTORY_0 : RB_TEX_RAYTRACED_SHADOWS_HISTORY_1);
		history_surface = p_render_buffers->get_texture(RB_SCOPE_RAYTRACED_SHADOWS, flip ? RB_TEX_RAYTRACED_SHADOWS_SURFACE_1 : RB_TEX_RAYTRACED_SHADOWS_SURFACE_0);
		surface = p_render_buffers->get_texture(RB_SCOPE_RAYTRACED_SHADOWS, flip ? RB_TEX_RAYTRACED_SHADOWS_SURFACE_0 : RB_TEX_RAYTRACED_SHADOWS_SURFACE_1);
	}

	Projection correction;
	correction.set_depth_correction(true);
	const Projection projection = correction * p_projection;
	const Projection world_to_clip = projection * Projection(p_cam_transform.affine_inverse());

	FilterPushConstant push_constant;
	memset(&push_constant, 0, sizeof(FilterPushConstant));
	push_constant.screen_size[0] = size.x;
	push_constant.screen_size[1] = size.y;
	// What the filter needs to get the distance along the view from a value of the depth buffer.
	const Projection inv_projection = projection.inverse();
	push_constant.depth_params[0] = inv_projection.columns[2][2];
	push_constant.depth_params[1] = inv_projection.columns[3][2];
	push_constant.depth_params[2] = inv_projection.columns[2][3];
	push_constant.depth_params[3] = inv_projection.columns[3][3];

	{
		TraceParams params;
		memset(&params, 0, sizeof(TraceParams));
		RendererRD::MaterialStorage::store_camera(inv_projection, params.inv_projection);
		RendererRD::MaterialStorage::store_transform(p_cam_transform, params.view_to_world);
		RendererRD::MaterialStorage::store_camera(r_history.valid ? r_history.world_to_clip : world_to_clip, params.prev_world_to_clip);
		const Vector3 prev_camera_position = r_history.valid ? r_history.camera_position : p_cam_transform.origin;
		params.prev_camera_position[0] = prev_camera_position.x;
		params.prev_camera_position[1] = prev_camera_position.y;
		params.prev_camera_position[2] = prev_camera_position.z;
		params.history_max = r_history.valid ? HISTORY_MAX_FRAMES : 0.0;
		params.screen_size[0] = size.x;
		params.screen_size[1] = size.y;
		params.ray_count = CLAMP(p_ray_count, 1, 8);
		params.frame = r_history.frame;
		params.light_count = p_light_count;
		params.orthogonal = p_projection.is_orthogonal();
		for (uint32_t i = 0; i < p_light_count; i++) {
			const Vector3 direction = p_lights[i].direction.normalized();
			params.lights[i].direction[0] = direction.x;
			params.lights[i].direction[1] = direction.y;
			params.lights[i].direction[2] = direction.z;
			// The rays go to points on the disc of the light, which is this wide at a distance of 1.
			params.lights[i].cone_radius = Math::tan(Math::deg_to_rad(CLAMP(p_lights[i].angular_distance, 0.0f, 90.0f) * 0.5f));
			params.lights[i].max_distance = p_lights[i].max_distance;
			params.lights[i].ray_length = MAX(p_lights[i].ray_length, 0.01f);
			push_constant.soft[i] = params.lights[i].cone_radius > 0.0f ? 1.0f : 0.0f;
		}
		RD::get_singleton()->buffer_update(trace_params_buffer, 0, sizeof(TraceParams), &params);
	}

	RD::get_singleton()->draw_command_begin_label("Raytraced Shadows");

	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();

	{
		const bool alpha = p_materials.has_surfaces();
		const TraceMode mode = soft ? (alpha ? TRACE_MODE_SOFT_ALPHA : TRACE_MODE_SOFT) : (alpha ? TRACE_MODE_HARD_ALPHA : TRACE_MODE_HARD);
		RID shader = trace_shader.version_get_shader(trace_shader_version, mode);
		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, trace_pipelines[mode].get_rid());

		RD::Uniform u_tlas(RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE, 0, p_tlas);
		RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, p_depth }));
		RD::Uniform u_params(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 6, trace_params_buffer);
		if (soft) {
			RD::Uniform u_history(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, history }));
			RD::Uniform u_history_surface(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ nearest_sampler, history_surface }));
			RD::Uniform u_dest(RD::UNIFORM_TYPE_IMAGE, 4, accumulated);
			RD::Uniform u_dest_surface(RD::UNIFORM_TYPE_IMAGE, 5, surface);
			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_tlas, u_depth, u_history, u_history_surface, u_dest, u_dest_surface, u_params), 0);
		} else {
			RD::Uniform u_dest(RD::UNIFORM_TYPE_IMAGE, 4, mask);
			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_tlas, u_depth, u_dest, u_params), 0);
		}
		if (alpha) {
			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, p_materials.get_uniform_set(shader), RaytracingMaterials::UNIFORM_SET);
		}

		RD::get_singleton()->compute_list_dispatch_threads(compute_list, size.x, size.y, 1);
	}

	RD::get_singleton()->compute_list_add_barrier(compute_list);

	// The filter runs along X into a texture between the passes, and then along Y into the mask.
	// Hard shadows were traced into the mask, and only get their edges smoothed.
	for (int i = 0; i < 2; i++) {
		RID shader = filter_shader.version_get_shader(filter_shader_version, 0);
		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, filter_pipeline.get_rid());

		RD::Uniform u_source(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest_sampler, i == 1 ? filtered : (soft ? accumulated : mask) }));
		RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, p_depth }));
		RD::Uniform u_dest(RD::UNIFORM_TYPE_IMAGE, 0, i == 0 ? filtered : mask);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_source, u_depth), 0);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_dest), 1);

		push_constant.axis[0] = i == 0 ? 1 : 0;
		push_constant.axis[1] = i == 0 ? 0 : 1;
		RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(FilterPushConstant));

		RD::get_singleton()->compute_list_dispatch_threads(compute_list, size.x, size.y, 1);
		RD::get_singleton()->compute_list_add_barrier(compute_list);
	}

	RD::get_singleton()->compute_list_end();

	RD::get_singleton()->draw_command_end_label();

	r_history.world_to_clip = world_to_clip;
	r_history.camera_position = p_cam_transform.origin;
	r_history.frame++;
	r_history.valid = soft;
}
