/**************************************************************************/
/*  fsr4.h                                                                */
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

// AMD only provides FSR 4 as a library for Windows. On Linux, the ffx-vk-linux library can load it.
#if defined(VULKAN_ENABLED) && (defined(WINDOWS_ENABLED) || (defined(LINUXBSD_ENABLED) && defined(__x86_64__)))
#define FSR4_ENABLED
#endif

#ifdef FSR4_ENABLED

#include "core/templates/local_vector.h"
#include "core/templates/paged_allocator.h"
#include "servers/rendering/rendering_device_driver.h"

namespace RendererRD {

struct FSR4Context;

// Upscales with the FidelityFX library from AMD, which picks FSR 4 or an older version depending on the GPU.
// The library is not part of the engine. It is used when its files are next to the executable.
class FSR4Effect {
public:
	struct Parameters {
		FSR4Context *context = nullptr;
		Size2i internal_size;
		RID color;
		RID depth;
		RID velocity;
		RID reactive; // Only used when needs_reactive_mask() returns true.
		RID output;
		float z_near = 0.0f;
		float z_far = 0.0f;
		float fovy = 0.0f;
		Vector2 jitter;
		float delta_time = 0.0f;
		float sharpness = 0.0f;
	};

private:
	struct CallbackArgs;
	struct Functions;

	struct PendingFree {
		FSR4Context *context = nullptr;
		uint64_t frame = 0;
	};

	bool available = false;
	void *library = nullptr;
	Functions *functions = nullptr;
	PagedAllocator<CallbackArgs, true, 16> args_allocator;
	LocalVector<PendingFree> pending_frees;

	// Set once the version chosen by the library couldn't be created, but an older one could.
	bool version_override = false;
	uint64_t version_override_id = 0;

	static void _callback(RDD *p_driver, RDD::CommandBufferID p_command_buffer, CallbackArgs *p_args);
	bool _create_context_with_older_version(FSR4Context *p_context);
	void _destroy_context(FSR4Context *p_context);

public:
	static String get_library_path(bool p_d3d12);

	bool is_available() const { return available; }
	FSR4Context *create_context(Size2i p_max_internal_size, Size2i p_target_size, bool p_dynamic_resolution);
	bool needs_reactive_mask(const FSR4Context *p_context) const; // Only versions before FSR 4 use the mask.
	String get_version(const FSR4Context *p_context) const; // Of the upscaler that the library chose.
	void free_context(FSR4Context *p_context);
	void upscale(const Parameters &p_params);

	// Destroys the contexts that the GPU no longer uses. Must be called every frame.
	void update();

	FSR4Effect();
	~FSR4Effect();
};

} // namespace RendererRD

#endif // FSR4_ENABLED
