/**************************************************************************/
/*  raytraced_shadows.h                                                   */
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

#pragma once

#include "servers/rendering/renderer_rd/pipeline_deferred_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/raytraced_shadows.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/raytraced_shadows_filter.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/raytracing_materials.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"

#define RB_SCOPE_RAYTRACED_SHADOWS SNAME("raytraced_shadows")

#define RB_TEX_RAYTRACED_SHADOWS_MASK SNAME("mask")
#define RB_TEX_RAYTRACED_SHADOWS_HISTORY_0 SNAME("history_0")
#define RB_TEX_RAYTRACED_SHADOWS_HISTORY_1 SNAME("history_1")
#define RB_TEX_RAYTRACED_SHADOWS_SURFACE_0 SNAME("surface_0")
#define RB_TEX_RAYTRACED_SHADOWS_SURFACE_1 SNAME("surface_1")
#define RB_TEX_RAYTRACED_SHADOWS_FILTERED SNAME("filtered")

namespace RendererRD {

// Shadows of directional lights from hardware raytracing, for the opaque surfaces that the camera sees.
// The result is a mask with one channel for each light, which the scene shader reads in place of the shadow cascades.
// It needs a device with ray query support and a TLAS of the scene.
//
// The soft shadows follow the idea of "Ray Traced Shadows: Maintaining Real-Time Frame Rates" by Boksansky, Wimmer and Bittner
// (Ray Tracing Gems, 2019): a few rays inside the cone of the light, blended over a few frames and filtered along the surface.
class RaytracedShadows {
public:
	// One channel of the mask for each light.
	static const uint32_t MAX_LIGHTS = 4;

	struct Light {
		Vector3 direction; // Towards the light, in world space.
		float angular_distance = 0.0; // The size of the light in degrees, as seen from the scene. 0 gives hard shadows.
		float max_distance = 100.0; // Surfaces further away from the camera than this get no shadow.
		float ray_length = 100.0; // What is further away from a surface than this casts no shadow on it.
	};

	// Kept for each viewport, to find the result of the previous frame.
	struct History {
		Projection world_to_clip;
		Vector3 camera_position;
		uint32_t frame = 0;
		uint64_t last_drawn_frame = 0;
		uint32_t light_count = 0;
		bool valid = false;
	};

private:
	enum TraceMode {
		TRACE_MODE_SOFT,
		TRACE_MODE_HARD, // No light has a size. The mask is written without history.
		TRACE_MODE_SOFT_ALPHA, // As above, where some surfaces have holes cut by their material.
		TRACE_MODE_HARD_ALPHA,
		TRACE_MODE_MAX,
	};

	struct LightParams {
		float direction[3];
		float cone_radius;

		float max_distance;
		float ray_length;
		float pad[2];
	};

	struct TraceParams {
		float inv_projection[16];
		float view_to_world[16];
		float prev_world_to_clip[16];

		float prev_camera_position[3];
		float history_max;

		int32_t screen_size[2];
		int32_t ray_count;
		uint32_t frame;

		uint32_t light_count;
		uint32_t orthogonal;
		uint32_t pad[2];

		LightParams lights[MAX_LIGHTS];
	};

	struct FilterPushConstant {
		int32_t screen_size[2];
		int32_t axis[2];

		float soft[4]; // 1 for the lights whose shadows are soft. The others only get their edges smoothed.
		float depth_params[4];
	};

	RaytracedShadowsShaderRD trace_shader;
	RID trace_shader_version;
	PipelineDeferredRD trace_pipelines[TRACE_MODE_MAX];
	RID trace_params_buffer;

	RaytracedShadowsFilterShaderRD filter_shader;
	RID filter_shader_version;
	PipelineDeferredRD filter_pipeline;

	RID nearest_sampler;

public:
	RaytracedShadows(const RaytracingMaterials &p_materials);
	~RaytracedShadows();

	// Writes the shadows of p_lights to the channels of the mask of p_render_buffers, 1 where a surface is lit.
	// p_projection and p_cam_transform are those that the depth buffer was drawn with.
	void process(Ref<RenderSceneBuffersRD> p_render_buffers, History &r_history, RID p_tlas, RaytracingMaterials &p_materials, RID p_depth, const Projection &p_projection, const Transform3D &p_cam_transform, const Light *p_lights, uint32_t p_light_count, int p_ray_count);
};

} // namespace RendererRD
