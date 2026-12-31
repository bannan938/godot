/**************************************************************************/
/*  test_image_loader_ies.h                                               */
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

#include "../image_loader_ies.h"

#include "core/io/file_access.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

namespace TestImageLoaderIES {

static Ref<Image> load_ies(const String &p_text, Error &r_error) {
	const String path = TestUtils::get_temp_path("lamp.ies");
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	file->store_string(p_text);
	file->close();

	Ref<Image> image;
	image.instantiate();
	r_error = image->load(path);
	return image;
}

// Brightness between 0 and 1 at the given angle from straight down.
static float get_brightness(const Ref<Image> &p_image, float p_angle, float p_turn = 0.5) {
	const int y = CLAMP(int((180.0 - p_angle) / 180.0 * p_image->get_height()), 0, p_image->get_height() - 1);
	return p_image->get_pixel(int(p_turn * p_image->get_width()), y).srgb_to_linear().r;
}

static const char *HEADER = "IESNA:LM-63-2002\n[TEST] 1\n[MANUFAC] None\nTILT=NONE\n";

TEST_CASE("[Image][IES] Lamp with the same light all around") {
	Error err;
	Ref<Image> image = load_ies(String(HEADER) + "1 1000 1.0 4 1 1 2 0.1 0.1 0\n1.0 1.0 10\n0 30 60 90\n0\n500, 1000, 250\n0\n", err);
	REQUIRE(err == OK);
	CHECK(image->get_format() == Image::FORMAT_L8);
	CHECK(get_brightness(image, 0) == doctest::Approx(0.5).epsilon(0.03));
	CHECK(get_brightness(image, 30) == doctest::Approx(1.0).epsilon(0.03));
	CHECK(get_brightness(image, 45) == doctest::Approx(0.625).epsilon(0.03));
	CHECK(get_brightness(image, 60) == doctest::Approx(0.25).epsilon(0.05));
	CHECK(get_brightness(image, 60, 0.1) == doctest::Approx(0.25).epsilon(0.05));
	CHECK_MESSAGE(get_brightness(image, 120) == 0.0, "There is no light where nothing was measured.");
}

TEST_CASE("[Image][IES] Lamp with four equal quarters and tilt data") {
	Error err;
	Ref<Image> image = load_ies("IESNA91\nTILT=INCLUDE\n1\n2\n0 90\n1 0.8\n1 1000 1.0 2 2 1 2 0 0 0 1 1 10\n0 90\n0 90\n100 100\n100 20\n", err);
	REQUIRE(err == OK);
	// 0 and 180 degrees around the lamp are bright, 90 and 270 degrees are dark.
	CHECK(get_brightness(image, 89, 0.0) == doctest::Approx(1.0).epsilon(0.05));
	CHECK(get_brightness(image, 89, 0.5) == doctest::Approx(1.0).epsilon(0.05));
	CHECK(get_brightness(image, 89, 0.25) == doctest::Approx(0.21).epsilon(0.1));
	CHECK(get_brightness(image, 89, 0.75) == doctest::Approx(0.21).epsilon(0.1));
}

TEST_CASE("[Image][IES] Lamp with a bright side") {
	Error err;
	Ref<Image> image = load_ies(String(HEADER) + "1 1000 1.0 2 5 1 2 0 0 0 1 1 10\n0 90\n0 90 180 270 360\n10 10\n10 100\n10 10\n10 10\n10 10\n", err);
	REQUIRE(err == OK);
	// 90 degrees is to the left (-X) when the lamp's front is -Z.
	CHECK(get_brightness(image, 89, 0.25) == doctest::Approx(1.0).epsilon(0.05));
	CHECK(get_brightness(image, 89, 0.75) == doctest::Approx(0.1).epsilon(0.1));
}

TEST_CASE("[Image][IES] Floodlight") {
	Error err;
	Ref<Image> image = load_ies(String(HEADER) + "1 1000 1.0 3 3 2 2 0 0 0 1 1 10\n-20 0 20\n-20 0 20\n0 0 0\n0 100 0\n0 0 0\n", err);
	REQUIRE(err == OK);
	// It points forward (-Z), which is at the edge of the panorama.
	CHECK(get_brightness(image, 90, 0.0) > 0.9);
	CHECK(get_brightness(image, 90, 0.5) == 0.0);
	CHECK(get_brightness(image, 0) == 0.0);
}

TEST_CASE("[Image][IES] Damaged files") {
	Error err;
	ERR_PRINT_OFF;
	load_ies("IESNA:LM-63-2002\n1 1000 1.0 1 1 1\n", err);
	CHECK(err != OK);
	load_ies(String(HEADER) + "1 1000 1.0 4 1 1 2 0 0 0 1 1 10\n0 30 60 90\n0\n500 1000\n", err);
	CHECK(err != OK);
	load_ies(String(HEADER) + "1 1000 1.0 2000000000 2000000000 1 2 0 0 0 1 1 10\n0\n", err);
	CHECK(err != OK);
	load_ies(String(HEADER) + "1 1000 1.0 2 1 1 2 0 0 0 1 1 10\n30 0\n0\n500 1000\n", err);
	CHECK(err != OK);
	load_ies(String(HEADER) + "1 1000 1.0 2 1 1 2 0 0 0 1 1 10\n0 90\n0\n0 0\n", err);
	CHECK(err != OK);
	ERR_PRINT_ON;
}

} // namespace TestImageLoaderIES
