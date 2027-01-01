/**************************************************************************/
/*  raytracing_materials.cpp                                              */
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

#include "raytracing_materials.h"

#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"

using namespace RendererRD;

uint32_t RaytracingMaterials::_texture_get_slot(RID p_texture) {
	HashMap<RID, uint32_t>::Iterator E = texture_slot_ids.find(p_texture);
	if (E) {
		texture_slots[E->value].last_used = update_count;
		return E->value;
	}

	uint32_t slot = texture_slots.size();
	if (slot == MAX_TEXTURES) {
		// Take the place of a texture that isn't in use anymore.
		for (slot = 0; slot < MAX_TEXTURES; slot++) {
			if (texture_slots[slot].last_used != update_count) {
				texture_slot_ids.erase(texture_slots[slot].texture);
				break;
			}
		}
		if (slot == MAX_TEXTURES) {
			WARN_PRINT_ONCE(vformat("Raytracing supports up to %d different albedo textures on materials with holes at a time. Surfaces with further textures are ignored by rays.", MAX_TEXTURES));
			return INVALID_ID;
		}
	} else {
		texture_slots.push_back(TextureSlot());
	}

	texture_slots[slot].texture = p_texture;
	texture_slots[slot].last_used = update_count;
	texture_slot_ids[p_texture] = slot;
	uniform_set_dirty = true;
	return slot;
}

void RaytracingMaterials::_material_update(MaterialStorage::MaterialData *p_material, const MaterialStorage::ShaderData *p_shader) {
	MaterialStorage::MaterialData::RaytracingAlpha &alpha = p_material->raytracing_alpha;
	alpha = MaterialStorage::MaterialData::RaytracingAlpha();
	alpha.dirty = false;

	// The names are those of BaseMaterial3D. A shader without the first four cuts its holes in a way that isn't known here.
	// The others are there with alpha scissor and alpha hash.
	const StringName names[6] = { SNAME("texture_albedo"), SNAME("albedo"), SNAME("uv1_scale"), SNAME("uv1_offset"), SNAME("alpha_scissor_threshold"), SNAME("alpha_hash_scale") };
	bool has[6];
	Variant values[6];
	for (int i = 0; i < 6; i++) {
		has[i] = p_shader->uniforms.has(names[i]);
		if (!has[i]) {
			if (i < 4) {
				return;
			}
			continue;
		}
		values[i] = MaterialStorage::get_singleton()->material_get_param(p_material->self, names[i]);
		if (values[i].get_type() == Variant::NIL) {
			values[i] = p_shader->get_default_parameter(names[i]);
		}
	}
	const bool has_scissor = has[4];
	const bool has_hash = has[5];
	if (p_shader->uniforms.has(SNAME("uv1_blend_sharpness"))) {
		// Triplanar mapping doesn't use the UVs.
		return;
	}

	const float albedo_alpha = values[1].get_type() == Variant::COLOR ? values[1].operator Color().a : 1.0f;
	if (albedo_alpha <= 0.0f) {
		return;
	}

	alpha.supported = true;
	alpha.clamp = p_shader->uniforms[names[0]].repeat == ShaderLanguage::REPEAT_DISABLE;
	alpha.albedo_alpha = albedo_alpha;
	alpha.has_clip = has_scissor || has_hash;
	if (has_scissor) {
		alpha.clip_threshold = values[4];
	} else if (has_hash) {
		// Alpha hash keeps a share of the pixels that is equal to the alpha. A ray gets all or nothing.
		alpha.clip_threshold = ALPHA_HASH_THRESHOLD;
	}
	// Alpha antialiasing moves the edge by an amount that depends on the size of the texture on the screen or in the
	// shadow map, up to its edge value. That is not followed here: such a surface is cut where it is without it.
	const Vector3 uv1_scale = values[2];
	const Vector3 uv1_offset = values[3];
	alpha.uv_scale = Vector2(uv1_scale.x, uv1_scale.y);
	alpha.uv_offset = Vector2(uv1_offset.x, uv1_offset.y);
	if (values[0].get_type() == Variant::RID) {
		alpha.texture = values[0];
	}
}

String RaytracingMaterials::get_shader_defines() const {
	return supported ? vformat("\n#define RAYTRACING_ALPHA_MAX_TEXTURES %d\n", MAX_TEXTURES) : String();
}

void RaytracingMaterials::begin() {
	update_count++;
	surfaces.clear();
}

uint32_t RaytracingMaterials::surface_get_id(void *p_surface, MaterialStorage::MaterialData *p_material, const MaterialStorage::ShaderData *p_shader, bool p_alpha_clip, float p_alpha_min) {
	if (!supported) {
		return INVALID_ID;
	}

	if (p_material->raytracing_alpha.dirty) {
		_material_update(p_material, p_shader);
	}
	const MaterialStorage::MaterialData::RaytracingAlpha &alpha = p_material->raytracing_alpha;
	if (!alpha.supported || (p_alpha_clip && !alpha.has_clip)) {
		return INVALID_ID;
	}

	// Where the material discards for more than one reason, the highest limit decides.
	const float alpha_min = MAX(p_alpha_clip ? alpha.clip_threshold : 0.0f, p_alpha_min) / alpha.albedo_alpha;
	if (alpha.texture.is_null()) {
		// Without a texture the alpha is the same everywhere.
		return alpha_min <= 1.0f ? SOLID_ID : INVALID_ID;
	}

	MeshStorage::RaytracingAttributes attributes;
	if (!MeshStorage::get_singleton()->mesh_surface_get_raytracing_attributes(p_surface, attributes)) {
		return INVALID_ID;
	}

	// The texture is looked up every time, as it can be replaced without a change of the material.
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	RID texture = texture_storage->texture_get_rd_texture(alpha.texture);
	if (texture.is_null()) {
		texture = texture_storage->texture_rd_get_default(TextureStorage::DEFAULT_RD_TEXTURE_WHITE);
	} else if (texture_storage->texture_get_type(alpha.texture) != TextureStorage::TYPE_2D) {
		return INVALID_ID;
	}

	AlphaSurface surface;
	surface.texture = _texture_get_slot(texture);
	if (surface.texture == INVALID_ID) {
		return INVALID_ID;
	}

	surface.uv_address[0] = uint32_t(attributes.uv_address);
	surface.uv_address[1] = uint32_t(attributes.uv_address >> 32);
	surface.index_address[0] = uint32_t(attributes.index_address);
	surface.index_address[1] = uint32_t(attributes.index_address >> 32);
	surface.uv_stride = attributes.uv_stride / sizeof(uint32_t);
	surface.flags = (attributes.uv_compressed ? FLAG_UV_16_BIT : 0) | (attributes.index_address != 0 ? FLAG_INDEXED : 0) | (attributes.index_16_bit ? FLAG_INDEX_16_BIT : 0) | (alpha.clamp ? FLAG_CLAMP : 0);
	surface.alpha_min = alpha_min;

	Vector2 scale = alpha.uv_scale;
	Vector2 offset = alpha.uv_offset;
	if (attributes.uv_scaled) {
		// The same as (uv - 0.5) * uv_scale before the scale and offset of the material.
		scale *= attributes.uv_scale;
		offset -= scale * 0.5;
	}
	surface.uv_scale[0] = scale.x;
	surface.uv_scale[1] = scale.y;
	surface.uv_offset[0] = offset.x;
	surface.uv_offset[1] = offset.y;

	surfaces.push_back(surface);
	return surfaces.size() - 1;
}

void RaytracingMaterials::end() {
	if (surfaces.is_empty()) {
		return;
	}

	if (surface_buffer.is_null() || surfaces.size() > surface_buffer_capacity) {
		if (surface_buffer.is_valid()) {
			// This frees the uniform set too.
			RD::get_singleton()->free_rid(surface_buffer);
		}
		surface_buffer_capacity = MAX(64u, Math::next_power_of_2(uint32_t(surfaces.size())));
		surface_buffer = RD::get_singleton()->storage_buffer_create(surface_buffer_capacity * sizeof(AlphaSurface));
	}
	RD::get_singleton()->buffer_update(surface_buffer, 0, surfaces.size() * sizeof(AlphaSurface), surfaces.ptr());
}

RID RaytracingMaterials::get_uniform_set(RID p_shader) {
	ERR_FAIL_COND_V(surfaces.is_empty(), RID());

	// The uniform set is freed along with any of its textures.
	const bool valid = uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(uniform_set);
	if (valid && !uniform_set_dirty) {
		return uniform_set;
	}
	if (valid) {
		RD::get_singleton()->free_rid(uniform_set);
	}

	const RID white = TextureStorage::get_singleton()->texture_rd_get_default(TextureStorage::DEFAULT_RD_TEXTURE_WHITE);

	RD::Uniform u_surfaces(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, surface_buffer);
	RD::Uniform u_sampler(RD::UNIFORM_TYPE_SAMPLER, 1, sampler);
	RD::Uniform u_textures;
	u_textures.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
	u_textures.binding = 2;
	for (uint32_t i = 0; i < MAX_TEXTURES; i++) {
		RID texture = white;
		if (i < texture_slots.size()) {
			if (RD::get_singleton()->texture_is_valid(texture_slots[i].texture)) {
				texture = texture_slots[i].texture;
			} else {
				// Leave the slot for another texture.
				texture_slot_ids.erase(texture_slots[i].texture);
				texture_slots[i] = TextureSlot();
			}
		}
		u_textures.append_id(texture);
	}

	uniform_set = RD::get_singleton()->uniform_set_create(Vector<RD::Uniform>({ u_surfaces, u_sampler, u_textures }), p_shader, UNIFORM_SET);
	uniform_set_dirty = false;
	return uniform_set;
}

RaytracingMaterials::RaytracingMaterials() {
	RenderingDevice *rd = RD::get_singleton();
	// Leave some textures for the shader itself.
	const uint64_t textures_needed = MAX_TEXTURES + 16;
	supported = rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS) && rd->limit_get(RD::LIMIT_MAX_TEXTURES_PER_UNIFORM_SET) >= textures_needed && rd->limit_get(RD::LIMIT_MAX_TEXTURES_PER_SHADER_STAGE) >= textures_needed;

	if (supported) {
		RD::SamplerState sampler_state;
		sampler_state.mag_filter = RD::SAMPLER_FILTER_LINEAR;
		sampler_state.min_filter = RD::SAMPLER_FILTER_LINEAR;
		sampler_state.repeat_u = RD::SAMPLER_REPEAT_MODE_REPEAT;
		sampler_state.repeat_v = RD::SAMPLER_REPEAT_MODE_REPEAT;
		sampler = rd->sampler_create(sampler_state);
	}
}

RaytracingMaterials::~RaytracingMaterials() {
	if (uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(uniform_set)) {
		RD::get_singleton()->free_rid(uniform_set);
	}
	if (surface_buffer.is_valid()) {
		RD::get_singleton()->free_rid(surface_buffer);
	}
	if (sampler.is_valid()) {
		RD::get_singleton()->free_rid(sampler);
	}
}
