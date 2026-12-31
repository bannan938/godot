/**************************************************************************/
/*  dynamic_scaling_3d.h                                                  */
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

// Chooses the 3D scale of a viewport from the time that the GPU needs to draw it, so that the time stays below a target.
// The scale moves in a few fixed steps, as every change creates the render buffers again.
class DynamicScaling3D {
	// A lower scale is chosen when the average time has been above the target for this many measurements in a row.
	static constexpr int MEASUREMENTS_BEFORE_LOWERING = 8;
	// A higher scale is chosen when the time expected at that scale has been low enough for this many measurements in a row.
	static constexpr int MEASUREMENTS_BEFORE_RAISING = 60;
	// Measurements that are skipped after a change. The first ones still belong to frames drawn at the old scale.
	static constexpr int MEASUREMENTS_SKIPPED_AFTER_CHANGE = 8;
	// The scale is only raised if the time expected at the higher scale is below this part of the target.
	// This keeps the scale from going back and forth when the time is close to the target.
	static constexpr float RAISE_HEADROOM = 0.85f;
	static constexpr float LOWER_HEADROOM = 0.95f;
	static constexpr float SMOOTHING = 0.2f;
	// A measurement counts as this many times the target at most, so that a single long frame does not lower the scale.
	static constexpr float MAX_TIME_RATIO = 2.0f;

	float min_scale = 0.5f;
	float max_scale = 1.0f;
	float scale = 1.0f;
	float average_time = -1.0f; // Negative when there is no measurement yet.
	int measurements_above = 0;
	int measurements_below = 0;
	int measurements_to_skip = 0;

	float _get_lower_scale(float p_scale) const;
	float _get_higher_scale(float p_scale) const;
	bool _set_scale(float p_scale);

public:
	// The scale stays between these. It starts at the maximum.
	void set_range(float p_min_scale, float p_max_scale);
	float get_scale() const { return scale; }

	// Takes the GPU time of one frame and the target, both in milliseconds. Returns true if the scale has changed.
	bool update(float p_time, float p_target_time);
};
