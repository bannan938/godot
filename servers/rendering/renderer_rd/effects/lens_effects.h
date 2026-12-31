/**************************************************************************/
/*  lens_effects.h                                                        */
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

#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/lens_effects.glsl.gen.h"

namespace RendererRD {

class LensEffects {
public:
	struct Settings {
		float vignette_intensity = 0.0;
		float vignette_smoothness = 0.5;
		float chromatic_aberration = 0.0;
		float film_grain = 0.0;
		// Changes the grain from frame to frame.
		float time = 0.0;
		// The destination holds linear values (an HDR target) instead of sRGB encoded ones.
		bool linear_output = false;
		bool bilinear_filtering = true;
	};

private:
	enum Flags {
		FLAG_LINEAR_OUTPUT = (1 << 0),
	};

	struct PushConstant {
		float vignette_intensity;
		float vignette_start;
		float chromatic_aberration;
		float film_grain;

		float grain_seed;
		uint32_t flags;
		float pad[2];
	};

	// Created when a camera first uses a lens effect, so that projects that use none have no pipelines for it.
	bool initialized = false;
	LensEffectsShaderRD shader;
	RID shader_version;
	PipelineCacheRD pipeline;

	void _initialize();

public:
	void process(RID p_source_texture, RID p_dest_texture, const Settings &p_settings);

	LensEffects();
	~LensEffects();
};

} // namespace RendererRD
