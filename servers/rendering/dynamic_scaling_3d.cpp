/**************************************************************************/
/*  dynamic_scaling_3d.cpp                                                */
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

#include "dynamic_scaling_3d.h"

#include "core/math/math_funcs.h"

// From high to low. 0.77, 0.67, 0.59, 0.5 and 0.33 are the scales that AMD recommends for FSR.
static const float SCALE_STEPS[] = { 1.0f, 0.85f, 0.77f, 0.67f, 0.59f, 0.5f, 0.4f, 0.33f, 0.25f };
static const int SCALE_STEP_COUNT = sizeof(SCALE_STEPS) / sizeof(SCALE_STEPS[0]);
static const float SCALE_EPSILON = 0.001f;

float DynamicScaling3D::_get_lower_scale(float p_scale) const {
	for (int i = 0; i < SCALE_STEP_COUNT; i++) {
		if (SCALE_STEPS[i] < p_scale - SCALE_EPSILON && SCALE_STEPS[i] > min_scale + SCALE_EPSILON) {
			return SCALE_STEPS[i];
		}
	}
	return min_scale < p_scale - SCALE_EPSILON ? min_scale : p_scale;
}

float DynamicScaling3D::_get_higher_scale(float p_scale) const {
	for (int i = SCALE_STEP_COUNT - 1; i >= 0; i--) {
		if (SCALE_STEPS[i] > p_scale + SCALE_EPSILON && SCALE_STEPS[i] < max_scale - SCALE_EPSILON) {
			return SCALE_STEPS[i];
		}
	}
	return max_scale > p_scale + SCALE_EPSILON ? max_scale : p_scale;
}

bool DynamicScaling3D::_set_scale(float p_scale) {
	measurements_above = 0;
	measurements_below = 0;
	if (p_scale == scale) {
		return false;
	}

	scale = p_scale;
	average_time = -1.0f;
	measurements_to_skip = MEASUREMENTS_SKIPPED_AFTER_CHANGE;
	return true;
}

void DynamicScaling3D::set_range(float p_min_scale, float p_max_scale) {
	if (p_min_scale == min_scale && p_max_scale == max_scale) {
		return;
	}

	// A raised maximum is taken at once, instead of step by step. The new maximum is what was asked for.
	const bool was_at_max = scale >= max_scale - SCALE_EPSILON;
	max_scale = p_max_scale;
	min_scale = MIN(p_min_scale, p_max_scale);
	_set_scale(was_at_max ? max_scale : CLAMP(scale, min_scale, max_scale));
}

bool DynamicScaling3D::update(float p_time, float p_target_time) {
	if (p_time <= 0.0f || p_target_time <= 0.0f) {
		return false;
	}

	if (measurements_to_skip > 0) {
		measurements_to_skip--;
		return false;
	}

	const float time = MIN(p_time, p_target_time * MAX_TIME_RATIO);
	average_time = average_time < 0.0f ? time : Math::lerp(average_time, time, SMOOTHING);

	if (average_time > p_target_time) {
		measurements_below = 0;
		measurements_above++;
		if (measurements_above < MEASUREMENTS_BEFORE_LOWERING) {
			return false;
		}

		// The time is taken to follow the number of pixels. Go down until it is expected to fit.
		float new_scale = scale;
		while (true) {
			const float lower_scale = _get_lower_scale(new_scale);
			if (lower_scale == new_scale) {
				break;
			}
			new_scale = lower_scale;
			const float ratio = new_scale / scale;
			if (average_time * ratio * ratio <= p_target_time * LOWER_HEADROOM) {
				break;
			}
		}
		return _set_scale(new_scale);
	}
	measurements_above = 0;

	const float higher_scale = _get_higher_scale(scale);
	const float ratio = higher_scale / scale;
	if (higher_scale != scale && average_time * ratio * ratio < p_target_time * RAISE_HEADROOM) {
		measurements_below++;
		if (measurements_below < MEASUREMENTS_BEFORE_RAISING) {
			return false;
		}
		return _set_scale(higher_scale);
	}
	measurements_below = 0;

	return false;
}
