// Lets rays pass through the holes that the alpha of a material cuts into a surface.
// Needs the defines of RendererRD::RaytracingMaterials and these extensions, to be enabled by the shader:
// GL_EXT_ray_query, GL_EXT_nonuniform_qualifier, GL_EXT_buffer_reference and GL_EXT_buffer_reference_uvec2.
//
// Surfaces with holes are the only ones that are not opaque in the acceleration structure. Trace them with:
//
// rayQueryInitializeEXT(ray_query, tlas, RAYTRACING_ALPHA_RAY_FLAGS, ...);
// while (rayQueryProceedEXT(ray_query)) {
// 	if (ray_candidate_is_solid(ray_query)) {
// 		rayQueryConfirmIntersectionEXT(ray_query);
// 	}
// }

#ifdef RAYTRACING_ALPHA_MAX_TEXTURES

#define RAYTRACING_ALPHA_RAY_FLAGS gl_RayFlagsNoneEXT

#define RAYTRACING_ALPHA_FLAG_UV_16_BIT (1 << 0)
#define RAYTRACING_ALPHA_FLAG_INDEXED (1 << 1)
#define RAYTRACING_ALPHA_FLAG_INDEX_16_BIT (1 << 2)
#define RAYTRACING_ALPHA_FLAG_CLAMP (1 << 3)

// Must match RaytracingMaterials::AlphaSurface.
struct RaytracingAlphaSurface {
	uvec2 uv_address; // Of the UV of the first vertex.
	uvec2 index_address;
	uint uv_stride; // In units of 4 bytes.
	uint flags;
	uint texture_index;
	float alpha_min;
	vec2 uv_scale;
	vec2 uv_offset;
};

layout(set = 1, binding = 0, std430) restrict readonly buffer RaytracingAlphaSurfaces {
	RaytracingAlphaSurface data[];
}
raytracing_alpha_surfaces;

layout(set = 1, binding = 1) uniform sampler raytracing_alpha_sampler;
layout(set = 1, binding = 2) uniform texture2D raytracing_alpha_textures[RAYTRACING_ALPHA_MAX_TEXTURES];

layout(buffer_reference, buffer_reference_align = 4, std430) restrict readonly buffer RaytracingMeshData {
	uint data[];
};

vec2 raytracing_alpha_get_uv(RaytracingAlphaSurface p_surface, uint p_index) {
	if (bool(p_surface.flags & RAYTRACING_ALPHA_FLAG_INDEXED)) {
		RaytracingMeshData indices = RaytracingMeshData(p_surface.index_address);
		if (bool(p_surface.flags & RAYTRACING_ALPHA_FLAG_INDEX_16_BIT)) {
			p_index = (indices.data[p_index >> 1] >> ((p_index & 1) * 16)) & 0xFFFF;
		} else {
			p_index = indices.data[p_index];
		}
	}

	RaytracingMeshData uvs = RaytracingMeshData(p_surface.uv_address);
	uint offset = p_index * p_surface.uv_stride;
	if (bool(p_surface.flags & RAYTRACING_ALPHA_FLAG_UV_16_BIT)) {
		return unpackUnorm2x16(uvs.data[offset]);
	}
	return uintBitsToFloat(uvec2(uvs.data[offset], uvs.data[offset + 1]));
}

// Whether the surface is solid where the ray meets the current candidate, a triangle.
bool ray_candidate_is_solid(rayQueryEXT p_ray_query) {
	RaytracingAlphaSurface surface = raytracing_alpha_surfaces.data[rayQueryGetIntersectionInstanceCustomIndexEXT(p_ray_query, false)];
	uint first_index = uint(rayQueryGetIntersectionPrimitiveIndexEXT(p_ray_query, false)) * 3;
	vec2 barycentrics = rayQueryGetIntersectionBarycentricsEXT(p_ray_query, false);

	vec2 uv = raytracing_alpha_get_uv(surface, first_index) * (1.0 - barycentrics.x - barycentrics.y);
	uv += raytracing_alpha_get_uv(surface, first_index + 1) * barycentrics.x;
	uv += raytracing_alpha_get_uv(surface, first_index + 2) * barycentrics.y;
	uv = uv * surface.uv_scale + surface.uv_offset;
	if (bool(surface.flags & RAYTRACING_ALPHA_FLAG_CLAMP)) {
		// The sampler repeats, so stay away from the edge by half a texel.
		vec2 half_texel = 0.5 / vec2(textureSize(sampler2D(raytracing_alpha_textures[nonuniformEXT(surface.texture_index)], raytracing_alpha_sampler), 0));
		uv = clamp(uv, half_texel, 1.0 - half_texel);
	}

	float alpha = textureLod(sampler2D(raytracing_alpha_textures[nonuniformEXT(surface.texture_index)], raytracing_alpha_sampler), uv, 0.0).a;
	return alpha >= surface.alpha_min;
}

#else

// There are no surfaces with holes, so the driver can leave out the code for them.
#define RAYTRACING_ALPHA_RAY_FLAGS gl_RayFlagsOpaqueEXT

bool ray_candidate_is_solid(rayQueryEXT p_ray_query) {
	return false;
}

#endif
