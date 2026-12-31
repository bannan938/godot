/**************************************************************************/
/*  test_radix_sort.cpp                                                   */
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

TEST_FORCE_LINK(test_radix_sort)

#include "core/math/random_pcg.h"
#include "core/templates/local_vector.h"
#include "core/templates/radix_sort.h"

namespace TestRadixSort {

struct Entry {
	uint64_t key = 0;
	uint32_t index = 0;
};

struct EntryKey {
	_FORCE_INLINE_ uint64_t operator()(const Entry &p_entry) const {
		return p_entry.key;
	}
};

struct FloatKey {
	_FORCE_INLINE_ uint32_t operator()(const float &p_value) const {
		return radix_sort_key_float(p_value);
	}
};

static void check_sorted_and_stable(uint64_t p_key_mask, uint32_t p_count) {
	RandomPCG rng(p_count);
	LocalVector<Entry> entries;
	LocalVector<Entry> scratch;
	entries.resize(p_count);
	scratch.resize(p_count);
	for (uint32_t i = 0; i < p_count; i++) {
		entries[i].key = ((uint64_t(rng.rand()) << 32) | rng.rand()) & p_key_mask;
		entries[i].index = i;
	}

	RadixSort<Entry, EntryKey, uint64_t> sorter;
	sorter.sort(entries.ptr(), scratch.ptr(), p_count);

	bool sorted = true;
	bool stable = true;
	for (uint32_t i = 1; i < p_count; i++) {
		if (entries[i - 1].key > entries[i].key) {
			sorted = false;
		}
		if (entries[i - 1].key == entries[i].key && entries[i - 1].index > entries[i].index) {
			stable = false;
		}
	}
	CHECK(sorted);
	CHECK(stable);
}

TEST_CASE("[RadixSort] Sorts 64-bit keys and keeps the order of equal keys") {
	// Keys that use every byte.
	check_sorted_and_stable(0xFFFFFFFFFFFFFFFF, 1000);
	// Few different keys, so that many elements are equal.
	check_sorted_and_stable(0x7, 1000);
	// Only some bytes differ, so that passes are skipped and the result ends in either buffer.
	check_sorted_and_stable(0x0000FF0000000000, 1000);
	check_sorted_and_stable(0x00FF00000000FF00, 1000);
	check_sorted_and_stable(0xFF00FF000000FF00, 1000);
	// All keys are equal.
	check_sorted_and_stable(0, 100);
	// Sizes around the smallest ones.
	check_sorted_and_stable(0xFFFF, 0);
	check_sorted_and_stable(0xFFFF, 1);
	check_sorted_and_stable(0xFFFF, 2);
	check_sorted_and_stable(0xFFFF, 3);
}

TEST_CASE("[RadixSort] Sorts floats with the float key") {
	float values[8] = { 3.5f, -1.0f, 0.0f, -250.25f, 1e20f, -0.0f, 0.001f, -1e-10f };
	float scratch[8];

	RadixSort<float, FloatKey> sorter;
	sorter.sort(values, scratch, 8);

	for (int i = 1; i < 8; i++) {
		CHECK(values[i - 1] <= values[i]);
	}
	CHECK(values[0] == -250.25f);
	CHECK(values[7] == 1e20f);
}

} // namespace TestRadixSort
