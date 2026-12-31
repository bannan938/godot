/**************************************************************************/
/*  test_dynamic_scaling_3d.cpp                                           */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_dynamic_scaling_3d)

#include "servers/rendering/dynamic_scaling_3d.h"

namespace TestDynamicScaling3D {

// Feeds the times of a GPU load that has a fixed part and a part that follows the number of pixels.
// Returns how often the scale changed.
static int run(DynamicScaling3D &p_control, int p_frames, float p_fixed_time, float p_pixel_time, float p_target_time, float p_noise = 0.0f) {
	int changes = 0;
	for (int i = 0; i < p_frames; i++) {
		const float scale = p_control.get_scale();
		// The time goes up and down around its mean.
		const float noise = p_noise * ((i % 2) == 0 ? 1.0f : -1.0f);
		const float time = (p_fixed_time + p_pixel_time * scale * scale) * (1.0f + noise);
		if (p_control.update(time, p_target_time)) {
			changes++;
		}
	}
	return changes;
}

TEST_CASE("[DynamicScaling3D] Scale stays at the maximum when the GPU is fast enough") {
	DynamicScaling3D control;
	control.set_range(0.5f, 1.0f);
	CHECK(control.get_scale() == doctest::Approx(1.0f));

	// For example a frame that is slow on the CPU only.
	CHECK(run(control, 1000, 1.0f, 4.0f, 12.0f, 0.05f) == 0);
	CHECK(control.get_scale() == doctest::Approx(1.0f));
}

TEST_CASE("[DynamicScaling3D] No automatic scaling without a target or a measurement") {
	DynamicScaling3D control;
	control.set_range(0.5f, 1.0f);
	CHECK(run(control, 1000, 1.0f, 40.0f, 0.0f) == 0);
	for (int i = 0; i < 100; i++) {
		CHECK_FALSE(control.update(0.0f, 12.0f));
	}
	CHECK(control.get_scale() == doctest::Approx(1.0f));
}

TEST_CASE("[DynamicScaling3D] Scale goes down under load and stays within the range") {
	DynamicScaling3D control;
	control.set_range(0.5f, 1.0f);

	// 21 ms at full scale, 12 ms are wanted: that needs a scale of about 0.74.
	run(control, 300, 1.0f, 20.0f, 12.0f);
	CHECK(control.get_scale() == doctest::Approx(0.67f));
	CHECK(1.0f + 20.0f * control.get_scale() * control.get_scale() <= 12.0f);

	// A load that can't be met ends at the minimum.
	run(control, 300, 1.0f, 200.0f, 12.0f);
	CHECK(control.get_scale() == doctest::Approx(0.5f));
}

TEST_CASE("[DynamicScaling3D] A single long frame does not lower the scale") {
	DynamicScaling3D control;
	control.set_range(0.5f, 1.0f);
	run(control, 100, 1.0f, 9.0f, 12.0f);
	CHECK_FALSE(control.update(60.0f, 12.0f));
	CHECK(run(control, 100, 1.0f, 9.0f, 12.0f) == 0);
	CHECK(control.get_scale() == doctest::Approx(1.0f));
}

TEST_CASE("[DynamicScaling3D] Scale does not go back and forth when the load is at the target") {
	DynamicScaling3D control;
	control.set_range(0.5f, 1.0f);

	// The time at full scale is the target, and goes up and down around it. One step down is allowed, coming back is not.
	const int changes = run(control, 5000, 2.0f, 10.0f, 12.0f, 0.05f);
	CHECK(changes <= 1);
	CHECK(control.get_scale() >= 0.85f - 0.001f);

	// The same slightly above the target, also for a load with no fixed part.
	DynamicScaling3D control_above;
	control_above.set_range(0.5f, 1.0f);
	CHECK(run(control_above, 5000, 0.0f, 12.5f, 12.0f, 0.05f) == 1);
	CHECK(control_above.get_scale() == doctest::Approx(0.85f));
}

TEST_CASE("[DynamicScaling3D] Scale comes back when the load is gone") {
	DynamicScaling3D control;
	control.set_range(0.5f, 1.0f);
	run(control, 300, 1.0f, 40.0f, 12.0f);
	CHECK(control.get_scale() == doctest::Approx(0.5f));

	// One step at a time, and not at once.
	CHECK(run(control, 30, 1.0f, 4.0f, 12.0f) == 0);
	run(control, 2000, 1.0f, 4.0f, 12.0f);
	CHECK(control.get_scale() == doctest::Approx(1.0f));
}

TEST_CASE("[DynamicScaling3D] Range limits the scale") {
	DynamicScaling3D control;
	control.set_range(0.6f, 0.8f);
	CHECK(control.get_scale() == doctest::Approx(0.8f));

	run(control, 300, 1.0f, 200.0f, 12.0f);
	CHECK(control.get_scale() == doctest::Approx(0.6f));

	// A new range keeps the scale inside.
	control.set_range(0.7f, 1.0f);
	CHECK(control.get_scale() == doctest::Approx(0.7f));

	// A minimum above the maximum is ignored.
	DynamicScaling3D control_small;
	control_small.set_range(0.9f, 0.5f);
	CHECK(control_small.get_scale() == doctest::Approx(0.5f));
	run(control_small, 300, 1.0f, 200.0f, 12.0f);
	CHECK(control_small.get_scale() == doctest::Approx(0.5f));
}

} // namespace TestDynamicScaling3D
