/**************************************************************************/
/*  raytracing_materials.h                                                */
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

#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"

namespace RendererRD {

// What rays need to know about surfaces with holes cut by their material (alpha scissor, alpha hash, depth pre-pass alpha).
// Rays test the albedo texture where they hit such a surface, see raytracing_alpha_inc.glsl.
class RaytracingMaterials {
public:
	static constexpr uint32_t INVALID_ID = UINT32_MAX;
	static constexpr uint32_t SOLID_ID = UINT32_MAX - 1;
	// The uniform set of raytracing_alpha_inc.glsl.
	static constexpr uint32_t UNIFORM_SET = 1;

private:
	// The size of the texture array in the shader.
	static constexpr uint32_t MAX_TEXTURES = 256;
	// A surface with alpha hash is solid for rays where its alpha is at least this.
	static constexpr float ALPHA_HASH_THRESHOLD = 0.5f;

	// Must match RaytracingAlphaSurface in raytracing_alpha_inc.glsl.
	struct AlphaSurface {
		uint32_t uv_address[2];
		uint32_t index_address[2];
		uint32_t uv_stride;
		uint32_t flags;
		uint32_t texture;
		float alpha_min;
		float uv_scale[2];
		float uv_offset[2];
	};

	enum AlphaSurfaceFlags {
		FLAG_UV_16_BIT = 1 << 0,
		FLAG_INDEXED = 1 << 1,
		FLAG_INDEX_16_BIT = 1 << 2,
		FLAG_CLAMP = 1 << 3,
	};

	struct TextureSlot {
		RID texture;
		uint64_t last_used = 0;
	};

	bool supported = false;
	uint64_t update_count = 0;

	LocalVector<AlphaSurface> surfaces;
	RID surface_buffer;
	uint32_t surface_buffer_capacity = 0;

	LocalVector<TextureSlot> texture_slots;
	HashMap<RID, uint32_t> texture_slot_ids;
	RID sampler;

	RID uniform_set;
	bool uniform_set_dirty = true;

	uint32_t _texture_get_slot(RID p_texture);
	static void _material_update(MaterialStorage::MaterialData *p_material, const MaterialStorage::ShaderData *p_shader);

public:
	// Shaders that include raytracing_alpha_inc.glsl need two variants: one without defines, for scenes without such
	// surfaces, and one with these defines, which are empty if the device doesn't support it.
	String get_shader_defines() const;

	// The surfaces are collected anew for each acceleration structure: begin(), then surface_get_id() for each
	// surface that is cut by its material, then end(), all outside of draw, compute and raytracing lists.
	void begin();
	// The ID goes into the instance in the acceleration structure, which must not be opaque.
	// The surface has a hole where its alpha is below the limit that alpha scissor or alpha hash give the material,
	// if p_alpha_clip, or below p_alpha_min.
	// Returns INVALID_ID if the holes of the surface can't be told from its material, or if all of it is a hole.
	// Returns SOLID_ID if the surface has no holes. The instance can be opaque then.
	uint32_t surface_get_id(void *p_surface, MaterialStorage::MaterialData *p_material, const MaterialStorage::ShaderData *p_shader, bool p_alpha_clip, float p_alpha_min);
	void end();

	// Whether rays can hit any such surface, which needs the variant with the defines.
	bool has_surfaces() const { return !surfaces.is_empty(); }
	// The uniform set for the variant with the defines. Only valid if there are such surfaces.
	RID get_uniform_set(RID p_shader);

	RaytracingMaterials();
	~RaytracingMaterials();
};

} // namespace RendererRD
