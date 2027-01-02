/**************************************************************************/
/*  fsr4.cpp                                                              */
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

#include "fsr4.h"

#ifdef FSR4_ENABLED

#include "core/os/os.h"
#include "core/string/print_string.h"
#include "drivers/vulkan/godot_vulkan.h"
#include "servers/rendering/rendering_device.h"

#ifndef WINDOWS_ENABLED
#define __declspec(m_attribute) // Used by the headers for functions that are not called here.
#endif
#include <thirdparty/amd-fidelityfx/api/include/ffx_api.h>
#include <thirdparty/amd-fidelityfx/api/include/ffx_api_types.h>
#include <thirdparty/amd-fidelityfx/api/include/vk/ffx_api_vk.h>
#include <thirdparty/amd-fidelityfx/upscalers/include/ffx_upscale.h>

#ifdef D3D12_ENABLED
#include <drivers/d3d12/godot_d3dx12.h>

// The headers for both drivers give the same names to different callback types. They are not used here.
#define PfnFfxResourceAllocatorFunc PfnFfxResourceAllocatorFuncDX12
#define PfnFfxResourceDeallocatorFunc PfnFfxResourceDeallocatorFuncDX12
#include <thirdparty/amd-fidelityfx/api/include/dx12/ffx_api_dx12.h>
#undef PfnFfxResourceAllocatorFunc
#undef PfnFfxResourceDeallocatorFunc
#endif // D3D12_ENABLED

using namespace RendererRD;

namespace RendererRD {

struct FSR4Context {
	ffxContext context = nullptr;
	Size2i target_size;
	bool reset = true;
	bool needs_reactive_mask = false;
	String version;

	// The library requires these to stay valid as long as the context exists.
	ffxCreateContextDescUpscale upscale_desc = {};
	ffxCreateContextDescUpscaleVersion version_desc = {};
	ffxOverrideVersion override_desc = {}; // Only part of the chain when an older version was asked for.
	ffxCreateBackendVKDesc backend_desc = {};
#ifdef D3D12_ENABLED
	ffxCreateBackendDX12Desc backend_desc_d3d12 = {};
#endif
};

} // namespace RendererRD

struct FSR4Effect::Functions {
	PfnFfxCreateContext create_context = nullptr;
	PfnFfxDestroyContext destroy_context = nullptr;
	PfnFfxQuery query = nullptr;
	PfnFfxDispatch dispatch = nullptr;
};

struct FSR4Effect::CallbackArgs {
	FSR4Effect *effect = nullptr;
	FSR4Context *context = nullptr;
	ffxDispatchDescUpscale desc = {};
};

static bool _is_d3d12() {
	return RD::get_singleton()->get_device_api_name() == "D3D12";
}

static FfxApiResource _get_resource(RID p_texture, const Size2i &p_size, uint32_t p_usage, uint32_t p_state) {
#ifdef D3D12_ENABLED
	if (_is_d3d12()) {
		return ffxApiGetResourceDX12((ID3D12Resource *)RD::get_singleton()->get_driver_resource(RD::DRIVER_RESOURCE_TEXTURE, p_texture), p_state, p_usage);
	}
#endif

	FfxApiResource resource = {};
	const VkFormat format = VkFormat(RD::get_singleton()->get_driver_resource(RD::DRIVER_RESOURCE_TEXTURE_DATA_FORMAT, p_texture));
	resource.resource = reinterpret_cast<void *>(RD::get_singleton()->get_driver_resource(RD::DRIVER_RESOURCE_TEXTURE, p_texture));
	resource.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
	resource.description.format = ffxApiGetSurfaceFormatVK(format);
	resource.description.width = p_size.width;
	resource.description.height = p_size.height;
	resource.description.depth = 1;
	resource.description.mipCount = 1;
	resource.description.usage = p_usage;
	if (ffxApiIsDepthFormat(format)) {
		resource.description.usage |= FFX_API_RESOURCE_USAGE_DEPTHTARGET;
	}
	if (ffxApiIsStencilFormat(format)) {
		resource.description.usage |= FFX_API_RESOURCE_USAGE_STENCILTARGET;
	}
	resource.state = p_state;
	return resource;
}

String FSR4Effect::get_library_path(bool p_d3d12) {
#ifdef WINDOWS_ENABLED
	const String file = p_d3d12 ? "amd_fidelityfx_loader_dx12.dll" : "amd_fidelityfx_loader_vk.dll";
#else
	const String file = "libffx_vk_linux.so";
#endif
	return OS::get_singleton()->get_executable_path().get_base_dir().path_join(file);
}

bool FSR4Effect::_create_context_with_older_version(FSR4Context *p_context) {
	// The backend description is the last one of the chain, and starts with the device.
	ffxApiHeader *backend_desc = p_context->version_desc.header.pNext;

	ffxQueryDescGetVersions versions_desc = {};
	versions_desc.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
	versions_desc.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
	versions_desc.device = &p_context->backend_desc.deviceContext;
#ifdef D3D12_ENABLED
	if (_is_d3d12()) {
		versions_desc.device = p_context->backend_desc_d3d12.device;
	}
#endif
	uint64_t version_count = 0;
	versions_desc.outputCount = &version_count;
	if (functions->query(nullptr, &versions_desc.header) != FFX_API_RETURN_OK || version_count == 0) {
		return false;
	}

	// The ids and names have to come from the same query, as their order may differ between queries.
	LocalVector<uint64_t> version_ids;
	LocalVector<const char *> version_names;
	version_ids.resize(version_count);
	version_names.resize(version_count);
	versions_desc.versionIds = version_ids.ptr();
	versions_desc.versionNames = version_names.ptr();
	if (functions->query(nullptr, &versions_desc.header) != FFX_API_RETURN_OK) {
		return false;
	}

	if (version_names[0] != nullptr && String(version_names[0]).begins_with("3.")) {
		// The newest version comes first. It is the one that the library chose, and that failed.
		return false;
	}

	backend_desc->pNext = &p_context->override_desc.header;
	for (uint64_t i = 0; i < version_count; i++) {
		if (version_names[i] == nullptr || !String(version_names[i]).begins_with("3.")) {
			continue;
		}
		p_context->override_desc.versionId = version_ids[i];
		p_context->context = nullptr;
		if (functions->create_context(&p_context->context, &p_context->upscale_desc.header, nullptr) == FFX_API_RETURN_OK) {
			// Contexts are created again when the size changes, so don't try the failing version each time.
			version_override = true;
			version_override_id = version_ids[i];
			return true;
		}
	}
	backend_desc->pNext = nullptr;
	return false;
}

FSR4Context *FSR4Effect::create_context(Size2i p_max_internal_size, Size2i p_target_size, bool p_dynamic_resolution) {
	ERR_FAIL_COND_V(!is_available(), nullptr);

	FSR4Context *context = memnew(FSR4Context);
	context->target_size = p_target_size;

	context->version_desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
#ifdef D3D12_ENABLED
	if (_is_d3d12()) {
		context->backend_desc_d3d12.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
		context->backend_desc_d3d12.device = (ID3D12Device *)RD::get_singleton()->get_driver_resource(RD::DRIVER_RESOURCE_LOGICAL_DEVICE);
		context->version_desc.header.pNext = &context->backend_desc_d3d12.header;
	} else
#endif
	{
		context->backend_desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
		context->backend_desc.deviceContext.vkDevice = (VkDevice)RD::get_singleton()->get_driver_resource(RD::DRIVER_RESOURCE_LOGICAL_DEVICE);
		context->backend_desc.deviceContext.vkPhysicalDevice = (VkPhysicalDevice)RD::get_singleton()->get_driver_resource(RD::DRIVER_RESOURCE_PHYSICAL_DEVICE);
		context->backend_desc.deviceContext.vkDeviceProcAddr = vkGetDeviceProcAddr;
		context->version_desc.header.pNext = &context->backend_desc.header;
	}
	context->version_desc.version = FFX_UPSCALER_VERSION;

	context->upscale_desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
	context->upscale_desc.header.pNext = &context->version_desc.header;
	context->upscale_desc.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
	if (p_dynamic_resolution) {
		// The internal size passed to upscale() may then be anything up to the maximum.
		context->upscale_desc.flags |= FFX_UPSCALE_ENABLE_DYNAMIC_RESOLUTION;
	}
	context->upscale_desc.maxRenderSize.width = p_max_internal_size.width;
	context->upscale_desc.maxRenderSize.height = p_max_internal_size.height;
	context->upscale_desc.maxUpscaleSize.width = p_target_size.width;
	context->upscale_desc.maxUpscaleSize.height = p_target_size.height;

	context->override_desc.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
	if (version_override) {
		context->override_desc.versionId = version_override_id;
		context->version_desc.header.pNext->pNext = &context->override_desc.header;
	}

	const ffxReturnCode_t result = functions->create_context(&context->context, &context->upscale_desc.header, nullptr);
	const bool use_older_version = result != FFX_API_RETURN_OK && !version_override && _create_context_with_older_version(context);
	if (result != FFX_API_RETURN_OK && !use_older_version) {
		memdelete(context);
		available = false; // Don't try again every frame.
		ERR_FAIL_V_MSG(nullptr, vformat("Couldn't create the FSR context (error %d). Falling back to FSR 2 scaling.", result));
	}

	ffxQueryGetProviderVersion version = {};
	version.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
	if (functions->query(&context->context, &version.header) == FFX_API_RETURN_OK && version.versionName != nullptr) {
		context->version = version.versionName;
		context->needs_reactive_mask = context->version.begins_with("3.");
		print_verbose(vformat("FSR: Upscaling with version %s, from at most %dx%d to %dx%d.", version.versionName, p_max_internal_size.width, p_max_internal_size.height, p_target_size.width, p_target_size.height));
	}
	if (use_older_version) {
		WARN_PRINT(vformat("Couldn't create the FSR 4 context (error %d). Using FSR %s instead.", result, context->version));
	}

	return context;
}

bool FSR4Effect::needs_reactive_mask(const FSR4Context *p_context) const {
	return p_context->needs_reactive_mask;
}

String FSR4Effect::get_version(const FSR4Context *p_context) const {
	return p_context->version;
}

void FSR4Effect::free_context(FSR4Context *p_context) {
	// The GPU may still be using the context, and the frame being recorded may too.
	PendingFree pending_free;
	pending_free.context = p_context;
	pending_free.frame = RD::get_singleton()->get_frames_drawn();
	pending_frees.push_back(pending_free);
}

void FSR4Effect::_destroy_context(FSR4Context *p_context) {
	functions->destroy_context(&p_context->context, nullptr);
	memdelete(p_context);
}

void FSR4Effect::update() {
	const uint64_t frame = RD::get_singleton()->get_frames_drawn();
	for (uint32_t i = 0; i < pending_frees.size();) {
		if (frame > pending_frees[i].frame + RD::get_singleton()->get_frame_delay()) {
			_destroy_context(pending_frees[i].context);
			pending_frees.remove_at_unordered(i);
		} else {
			i++;
		}
	}
}

void FSR4Effect::upscale(const Parameters &p_params) {
	CallbackArgs *args = args_allocator.alloc();
	args->effect = this;
	args->context = p_params.context;

	ffxDispatchDescUpscale &desc = args->desc;
	desc.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
	desc.color = _get_resource(p_params.color, p_params.internal_size, FFX_API_RESOURCE_USAGE_READ_ONLY, FFX_API_RESOURCE_STATE_COMPUTE_READ);
	desc.depth = _get_resource(p_params.depth, p_params.internal_size, FFX_API_RESOURCE_USAGE_READ_ONLY, FFX_API_RESOURCE_STATE_COMPUTE_READ);
	desc.motionVectors = _get_resource(p_params.velocity, p_params.internal_size, FFX_API_RESOURCE_USAGE_READ_ONLY, FFX_API_RESOURCE_STATE_COMPUTE_READ);
	if (p_params.reactive.is_valid()) {
		desc.reactive = _get_resource(p_params.reactive, p_params.internal_size, FFX_API_RESOURCE_USAGE_READ_ONLY, FFX_API_RESOURCE_STATE_COMPUTE_READ);
	}
	desc.output = _get_resource(p_params.output, p_params.context->target_size, FFX_API_RESOURCE_USAGE_UAV, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
	desc.jitterOffset.x = p_params.jitter.x;
	desc.jitterOffset.y = p_params.jitter.y;
	desc.motionVectorScale.x = float(p_params.internal_size.width);
	desc.motionVectorScale.y = float(p_params.internal_size.height);
	desc.renderSize.width = p_params.internal_size.width;
	desc.renderSize.height = p_params.internal_size.height;
	desc.upscaleSize.width = p_params.context->target_size.width;
	desc.upscaleSize.height = p_params.context->target_size.height;
	desc.enableSharpening = p_params.sharpness > 1e-6f;
	desc.sharpness = p_params.sharpness;
	desc.frameTimeDelta = p_params.delta_time * 1000.0f; // In milliseconds.
	desc.preExposure = 1.0f;
	desc.reset = p_params.context->reset;
	desc.cameraNear = p_params.z_near;
	desc.cameraFar = p_params.z_far;
	desc.cameraFovAngleVertical = p_params.fovy;
	desc.viewSpaceToMetersFactor = 1.0f;

	p_params.context->reset = false;

	const RD::CallbackResource resources[5] = {
		{ p_params.color, RD::CALLBACK_RESOURCE_TYPE_TEXTURE, RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE },
		{ p_params.depth, RD::CALLBACK_RESOURCE_TYPE_TEXTURE, RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE },
		{ p_params.velocity, RD::CALLBACK_RESOURCE_TYPE_TEXTURE, RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE },
		{ p_params.output, RD::CALLBACK_RESOURCE_TYPE_TEXTURE, RD::CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE },
		{ p_params.reactive, RD::CALLBACK_RESOURCE_TYPE_TEXTURE, RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE },
	};
	const Error err = RD::get_singleton()->driver_callback_add((RDD::DriverCallback)FSR4Effect::_callback, args, VectorView<RD::CallbackResource>(resources, p_params.reactive.is_valid() ? 5 : 4));
	if (err != OK) {
		args_allocator.free(args);
	}
}

void FSR4Effect::_callback(RDD *p_driver, RDD::CommandBufferID p_command_buffer, CallbackArgs *p_args) {
	FSR4Effect *effect = p_args->effect;
	p_args->desc.commandList = reinterpret_cast<void *>(p_driver->get_resource_native_handle(RDD::DRIVER_RESOURCE_COMMAND_BUFFER, p_command_buffer));
	const ffxReturnCode_t result = effect->functions->dispatch(&p_args->context->context, &p_args->desc.header);
	effect->args_allocator.free(p_args);
	if (result != FFX_API_RETURN_OK) {
		ERR_PRINT_ONCE(vformat("FSR 4 upscaling failed (error %d).", result));
	}
}

FSR4Effect::FSR4Effect() {
	if (!RD::get_singleton()->has_feature(RD::SUPPORTS_FSR4)) {
		return;
	}

	const String library_path = get_library_path(_is_d3d12());
	const Error err = OS::get_singleton()->open_dynamic_library(library_path, library);
	ERR_FAIL_COND_MSG(err != OK, "Couldn't open the FSR 4 library: " + library_path);

#ifndef WINDOWS_ENABLED
	// This library loads AMD's files for Windows, which are in the same folder.
	void *load_ptr = nullptr;
	void *error_ptr = nullptr;
	if (OS::get_singleton()->get_dynamic_library_symbol_handle(library, "ffxvkLoad", load_ptr) != OK ||
			OS::get_singleton()->get_dynamic_library_symbol_handle(library, "ffxvkError", error_ptr) != OK) {
		return;
	}
	if (((int (*)(const char *))load_ptr)(library_path.get_base_dir().utf8().get_data()) != 0) {
		ERR_FAIL_MSG(vformat("Couldn't load the FSR 4 library: %s. Falling back to FSR 2 scaling.", String::utf8(((const char *(*)())error_ptr)())));
	}
#endif

	void *create_context_ptr = nullptr;
	void *destroy_context_ptr = nullptr;
	void *query_ptr = nullptr;
	void *dispatch_ptr = nullptr;
	if (OS::get_singleton()->get_dynamic_library_symbol_handle(library, "ffxCreateContext", create_context_ptr) != OK ||
			OS::get_singleton()->get_dynamic_library_symbol_handle(library, "ffxDestroyContext", destroy_context_ptr) != OK ||
			OS::get_singleton()->get_dynamic_library_symbol_handle(library, "ffxQuery", query_ptr) != OK ||
			OS::get_singleton()->get_dynamic_library_symbol_handle(library, "ffxDispatch", dispatch_ptr) != OK) {
		OS::get_singleton()->close_dynamic_library(library);
		library = nullptr;
		return;
	}

	functions = memnew(Functions);
	functions->create_context = (PfnFfxCreateContext)create_context_ptr;
	functions->destroy_context = (PfnFfxDestroyContext)destroy_context_ptr;
	functions->query = (PfnFfxQuery)query_ptr;
	functions->dispatch = (PfnFfxDispatch)dispatch_ptr;
	available = true;
}

FSR4Effect::~FSR4Effect() {
	if (!pending_frees.is_empty()) {
		// Reading a buffer waits until the GPU has finished all frames.
		RID buffer = RD::get_singleton()->storage_buffer_create(sizeof(uint32_t));
		RD::get_singleton()->buffer_get_data(buffer);
		RD::get_singleton()->free_rid(buffer);
		for (const PendingFree &pending_free : pending_frees) {
			_destroy_context(pending_free.context);
		}
	}
	if (functions != nullptr) {
		memdelete(functions);
	}
	if (library != nullptr) {
		OS::get_singleton()->close_dynamic_library(library);
	}
}

#endif // FSR4_ENABLED
