/**************************************************************************/
/*  test_dir_access.cpp                                                   */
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

TEST_FORCE_LINK(test_dir_access)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "tests/test_utils.h"

namespace TestDirAccess {

static void _write(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

TEST_CASE("[DirAccess] Renaming a file onto an existing file") {
	const String from = TestUtils::get_temp_path("rename_from.txt");
	const String to = TestUtils::get_temp_path("rename_to.txt");
	_write(to, "old");

	// A missing source must not cost the existing file.
	DirAccess::remove_absolute(from);
	CHECK(DirAccess::rename_absolute(from, to) != OK);
	CHECK(FileAccess::get_file_as_string(to) == "old");

	_write(from, "new");
	CHECK(DirAccess::rename_absolute(from, to) == OK);
	CHECK_FALSE(FileAccess::exists(from));
	CHECK(FileAccess::get_file_as_string(to) == "new");

	DirAccess::remove_absolute(to);
}

} // namespace TestDirAccess
