/**************************************************************************/
/*  test_camera_attributes.cpp                                            */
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

TEST_FORCE_LINK(test_camera_attributes)

#ifndef _3D_DISABLED

#include "scene/resources/camera_attributes.h"

namespace TestCameraAttributes {

TEST_CASE("[SceneTree][CameraAttributes] Auto exposure histogram") {
	Ref<CameraAttributesPractical> attributes;
	attributes.instantiate();

	// The histogram is off by default, so that the picture of existing projects does not change.
	CHECK_FALSE(attributes->is_auto_exposure_histogram_enabled());
	CHECK(attributes->get_auto_exposure_histogram_low_percent() == doctest::Approx(10.0));
	CHECK(attributes->get_auto_exposure_histogram_high_percent() == doctest::Approx(90.0));

	attributes->set_auto_exposure_histogram_enabled(true);
	attributes->set_auto_exposure_histogram_low_percent(40.0);
	attributes->set_auto_exposure_histogram_high_percent(95.0);
	CHECK(attributes->is_auto_exposure_histogram_enabled());
	CHECK(attributes->get_auto_exposure_histogram_low_percent() == doctest::Approx(40.0));
	CHECK(attributes->get_auto_exposure_histogram_high_percent() == doctest::Approx(95.0));

	attributes->set_auto_exposure_histogram_enabled(false);
	CHECK_FALSE(attributes->is_auto_exposure_histogram_enabled());
}

TEST_CASE("[SceneTree][CameraAttributes] Lens effects") {
	Ref<CameraAttributesPractical> attributes;
	attributes.instantiate();

	// All lens effects are off by default, so that the picture of existing projects does not change.
	CHECK(attributes->get_lens_vignette_intensity() == doctest::Approx(0.0));
	CHECK(attributes->get_lens_vignette_smoothness() == doctest::Approx(0.5));
	CHECK(attributes->get_lens_chromatic_aberration() == doctest::Approx(0.0));
	CHECK(attributes->get_lens_film_grain() == doctest::Approx(0.0));

	attributes->set_lens_vignette_intensity(0.4);
	attributes->set_lens_vignette_smoothness(0.8);
	attributes->set_lens_chromatic_aberration(0.25);
	attributes->set_lens_film_grain(0.1);
	CHECK(attributes->get_lens_vignette_intensity() == doctest::Approx(0.4));
	CHECK(attributes->get_lens_vignette_smoothness() == doctest::Approx(0.8));
	CHECK(attributes->get_lens_chromatic_aberration() == doctest::Approx(0.25));
	CHECK(attributes->get_lens_film_grain() == doctest::Approx(0.1));
}

} // namespace TestCameraAttributes

#endif // _3D_DISABLED
