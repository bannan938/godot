/**************************************************************************/
/*  image_loader_ies.cpp                                                  */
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

#include "image_loader_ies.h"

#include "core/math/color.h"
#include "core/templates/local_vector.h"

// Reads the numbers after the header. They are separated by any mix of spaces, line breaks and commas.
struct NumberReader {
	Vector<String> tokens;
	int position = 0;
	bool failed = false;

	double next() {
		if (position >= tokens.size() || !tokens[position].is_valid_float()) {
			failed = true;
			return 0.0;
		}
		return tokens[position++].to_float();
	}

	bool read_angles(int p_count, LocalVector<float> &r_angles) {
		r_angles.resize(p_count);
		for (int i = 0; i < p_count; i++) {
			r_angles[i] = next();
			if (i > 0 && r_angles[i] <= r_angles[i - 1]) {
				return false;
			}
		}
		return !failed;
	}
};

// Finds the entry before `p_angle` and the weight of the entry after it.
static int find_angle(const LocalVector<float> &p_angles, float p_angle, float &r_weight) {
	r_weight = 0.0;
	if (p_angles.size() == 1 || p_angle <= p_angles[0]) {
		return 0;
	}
	int low = 0;
	int high = p_angles.size() - 1;
	if (p_angle >= p_angles[high]) {
		return high;
	}
	while (high - low > 1) {
		int middle = (low + high) / 2;
		if (p_angles[middle] <= p_angle) {
			low = middle;
		} else {
			high = middle;
		}
	}
	r_weight = (p_angle - p_angles[low]) / (p_angles[high] - p_angles[low]);
	return low;
}

// Moves an angle into the measured range. Lamps with symmetric light only list a part of the circle.
static float apply_symmetry(const LocalVector<float> &p_angles, float p_angle) {
	const float first = p_angles[0];
	const float last = p_angles[p_angles.size() - 1];
	if (p_angles.size() == 1) {
		return first;
	}
	float angle = Math::fposmod(p_angle, 360.0f);
	if (Math::is_equal_approx(last, 90.0f) && Math::is_zero_approx(first)) {
		// The four quarters are the same.
		angle = angle > 180.0f ? 360.0f - angle : angle;
		return angle > 90.0f ? 180.0f - angle : angle;
	}
	if (last <= 180.0f && first >= 0.0f) {
		// The two sides of the plane from 0 to 180 degrees are the same.
		return angle > 180.0f ? 360.0f - angle : angle;
	}
	if (Math::is_equal_approx(first, 90.0f) && Math::is_equal_approx(last, 270.0f)) {
		// The two sides of the plane from 90 to 270 degrees are the same.
		return angle < 90.0f ? 180.0f - angle : (angle > 270.0f ? 540.0f - angle : angle);
	}
	return angle;
}

float ImageLoaderIES::Profile::sample(const Vector3 &p_direction) const {
	float vertical;
	float horizontal;
	if (type == PHOTOMETRIC_TYPE_C) {
		// Vertical angles start straight down. Horizontal angles start at the front (-Z) and turn counterclockwise, seen from above.
		vertical = Math::rad_to_deg(Math::acos(CLAMP(-p_direction.y, -1.0f, 1.0f)));
		horizontal = apply_symmetry(horizontal_angles, Math::rad_to_deg(Math::atan2(-p_direction.x, -p_direction.z)));
	} else {
		// Both angles are 0 in the direction in which the lamp points.
		if (type == PHOTOMETRIC_TYPE_B) {
			horizontal = Math::rad_to_deg(Math::asin(CLAMP(p_direction.x, -1.0f, 1.0f)));
			vertical = Math::rad_to_deg(Math::atan2(p_direction.y, -p_direction.z));
		} else {
			horizontal = Math::rad_to_deg(Math::atan2(p_direction.x, -p_direction.z));
			vertical = Math::rad_to_deg(Math::asin(CLAMP(p_direction.y, -1.0f, 1.0f)));
		}
		// Symmetric lamps only list one side.
		if (horizontal_angles[0] >= 0.0f) {
			horizontal = Math::abs(horizontal);
		}
		if (vertical_angles[0] >= 0.0f) {
			vertical = Math::abs(vertical);
		}
		if (horizontal_angles.size() > 1 && (horizontal < horizontal_angles[0] || horizontal > horizontal_angles[horizontal_angles.size() - 1])) {
			return 0.0;
		}
	}

	// Nothing was measured outside of the vertical angles, usually as the lamp gives no light there.
	const uint32_t vertical_count = vertical_angles.size();
	if (vertical < vertical_angles[0] - 0.01f || vertical > vertical_angles[vertical_count - 1] + 0.01f) {
		return 0.0;
	}

	float vertical_weight;
	float horizontal_weight;
	const uint32_t v0 = find_angle(vertical_angles, vertical, vertical_weight);
	const uint32_t h0 = find_angle(horizontal_angles, horizontal, horizontal_weight);
	const uint32_t v1 = MIN(v0 + 1, vertical_count - 1);
	const uint32_t h1 = MIN(h0 + 1, horizontal_angles.size() - 1);
	const float a = Math::lerp(candela[h0 * vertical_count + v0], candela[h0 * vertical_count + v1], vertical_weight);
	const float b = Math::lerp(candela[h1 * vertical_count + v0], candela[h1 * vertical_count + v1], vertical_weight);
	return Math::lerp(a, b, horizontal_weight);
}

Error ImageLoaderIES::_parse(const String &p_text, Profile &r_profile) {
	// The header is free text up to the line that starts with "TILT=".
	int tilt = p_text.begins_with("TILT=") ? 0 : p_text.find("\nTILT=");
	if (tilt == -1) {
		tilt = p_text.find("\rTILT=");
	}
	ERR_FAIL_COND_V_MSG(tilt == -1, ERR_FILE_UNRECOGNIZED, "Not a valid IES file: The line \"TILT=\" is missing.");
	tilt = p_text.find_char('=', tilt) + 1;

	NumberReader reader;
	reader.tokens = p_text.substr(tilt).replace_char(',', ' ').split_spaces();
	ERR_FAIL_COND_V(reader.tokens.is_empty(), ERR_FILE_CORRUPT);

	const String tilt_mode = reader.tokens[reader.position++];
	if (tilt_mode == "INCLUDE") {
		// How the brightness changes with the angle at which the lamp is mounted. Not used.
		reader.next(); // Lamp to luminaire geometry.
		const int pair_count = reader.next();
		ERR_FAIL_COND_V(reader.failed || pair_count < 0 || pair_count > reader.tokens.size(), ERR_FILE_CORRUPT);
		for (int i = 0; i < pair_count * 2; i++) {
			reader.next();
		}
	} else {
		ERR_FAIL_COND_V_MSG(tilt_mode != "NONE", ERR_FILE_UNRECOGNIZED, "IES files that keep the tilt data in another file are not supported.");
	}

	reader.next(); // Number of lamps.
	reader.next(); // Lumens per lamp.
	reader.next(); // Candela multiplier. The brightness comes from the light, so only the shape matters.
	const int vertical_count = reader.next();
	const int horizontal_count = reader.next();
	r_profile.type = reader.next();
	for (int i = 0; i < 7; i++) {
		reader.next(); // Units, size of the opening, ballast factor, reserved value, watts.
	}
	ERR_FAIL_COND_V_MSG(reader.failed || vertical_count < 1 || horizontal_count < 1, ERR_FILE_CORRUPT, "The IES file is damaged: Values are missing.");
	ERR_FAIL_COND_V_MSG((int64_t)vertical_count * horizontal_count > reader.tokens.size(), ERR_FILE_CORRUPT, "The IES file is damaged: Values are missing.");
	ERR_FAIL_COND_V_MSG(r_profile.type < PHOTOMETRIC_TYPE_C || r_profile.type > PHOTOMETRIC_TYPE_A, ERR_FILE_UNRECOGNIZED, vformat("Unknown photometric type in IES file: %d.", r_profile.type));

	ERR_FAIL_COND_V_MSG(!reader.read_angles(vertical_count, r_profile.vertical_angles), ERR_FILE_CORRUPT, "The IES file is damaged: Invalid vertical angles.");
	ERR_FAIL_COND_V_MSG(!reader.read_angles(horizontal_count, r_profile.horizontal_angles), ERR_FILE_CORRUPT, "The IES file is damaged: Invalid horizontal angles.");

	r_profile.candela.resize(vertical_count * horizontal_count);
	for (float &candela : r_profile.candela) {
		candela = MAX(reader.next(), 0.0);
		r_profile.max_candela = MAX(r_profile.max_candela, candela);
	}
	ERR_FAIL_COND_V_MSG(reader.failed, ERR_FILE_CORRUPT, "The IES file is damaged: Values are missing.");
	ERR_FAIL_COND_V_MSG(!Math::is_finite(r_profile.max_candela) || r_profile.max_candela <= 0.0, ERR_FILE_CORRUPT, "The IES file describes a lamp without light.");
	return OK;
}

Error ImageLoaderIES::load_image(Ref<Image> p_image, Ref<FileAccess> f, BitField<ImageFormatLoader::LoaderFlags> p_flags, float p_scale) {
	// The header may contain text in old encodings.
	Vector<uint8_t> buffer = f->get_buffer(f->get_length() - f->get_position());
	ERR_FAIL_COND_V(buffer.is_empty(), ERR_FILE_CORRUPT);

	Profile profile;
	Error err = _parse(String::latin1(Span<char>((const char *)buffer.ptr(), buffer.size())), profile);
	if (err != OK) {
		return err;
	}

	// Two paraboloids are made from this, one above the other, so a square gives them the same resolution both ways.
	const int size = 512;
	Vector<uint8_t> data;
	data.resize(size * size);
	uint8_t *data_ptr = data.ptrw();
	const bool linear = p_flags.has_flag(FLAG_FORCE_LINEAR);

	for (int y = 0; y < size; y++) {
		const float theta = (y + 0.5f) / size * (float)Math::PI;
		for (int x = 0; x < size; x++) {
			const float phi = (x + 0.5f) / size * (float)Math::TAU;
			const Vector3 direction(-Math::sin(phi) * Math::sin(theta), Math::cos(theta), -Math::cos(phi) * Math::sin(theta));
			const float value = profile.sample(direction) / profile.max_candela;
			data_ptr[y * size + x] = Math::fast_ftoi(CLAMP(linear ? value : Color(value, value, value).linear_to_srgb().r, 0.0f, 1.0f) * 255.0f);
		}
	}

	p_image->set_data(size, size, false, Image::FORMAT_L8, data);
	return OK;
}

void ImageLoaderIES::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("ies");
}
