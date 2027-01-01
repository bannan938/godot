/**************************************************************************/
/*  raytraced_ao.h                                                        */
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
#include "servers/rendering/renderer_rd/shaders/effects/raytraced_ao.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/raytraced_ao_filter.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/raytracing_materials.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"

#define RB_SCOPE_RAYTRACED_AO SNAME("raytraced_ao")

#define RB_TEX_RAYTRACED_AO_HISTORY_0 SNAME("history_0")
#define RB_TEX_RAYTRACED_AO_HISTORY_1 SNAME("history_1")
#define RB_TEX_RAYTRACED_AO_FILTERED SNAME("filtered")

namespace RendererRD {

// Ambient occlusion from hardware raytracing, as a replacement for SSAO.
// It needs a device with ray query support and a TLAS of the scene.
class RaytracedAO {
public:
	struct Settings {
		float radius = 1.0;
		float intensity = 2.0;
		float power = 1.5;
		int ray_count = 1;
	};

	// Kept for each viewport, to find the result of the previous frame.
	struct History {
		Projection world_to_clip;
		Vector3 camera_position;
		uint32_t frame = 0;
		uint64_t last_drawn_frame = 0;
		bool valid = false;
	};

private:
	enum TraceMode {
		TRACE_MODE_OPAQUE,
		TRACE_MODE_ALPHA, // Some surfaces have holes cut by their material.
		TRACE_MODE_MAX,
	};

	enum FilterMode {
		FILTER_MODE_INTERMEDIATE,
		FILTER_MODE_FINAL,
		FILTER_MODE_MAX,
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

		float radius;
		uint32_t orthogonal;
		float pad[2];
	};

	struct FilterPushConstant {
		int32_t screen_size[2];
		int32_t axis[2];

		float intensity;
		float power;
		float pad[2];
	};

	RaytracedAoShaderRD trace_shader;
	RID trace_shader_version;
	PipelineDeferredRD trace_pipelines[TRACE_MODE_MAX];
	RID trace_params_buffer;

	RaytracedAoFilterShaderRD filter_shader;
	RID filter_shader_version;
	PipelineDeferredRD filter_pipelines[FILTER_MODE_MAX];

	RID nearest_sampler;

public:
	RaytracedAO(const RaytracingMaterials &p_materials);
	~RaytracedAO();

	// Writes the ambient occlusion of the view to p_dest, which is read by the scene shader.
	// p_projection and p_cam_transform are those that the depth buffer was drawn with.
	void process(Ref<RenderSceneBuffersRD> p_render_buffers, History &r_history, RID p_tlas, RaytracingMaterials &p_materials, RID p_depth, RID p_normal_roughness, RID p_dest, const Projection &p_projection, const Transform3D &p_cam_transform, const Settings &p_settings);
};

} // namespace RendererRD
