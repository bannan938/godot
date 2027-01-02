/**************************************************************************/
/*  test_resource.cpp                                                     */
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

TEST_FORCE_LINK(test_resource)

#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/os/semaphore.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "scene/main/node.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#include <functional>

namespace TestResource {

enum TestDuplicateMode {
	TEST_MODE_RESOURCE_DUPLICATE_SHALLOW,
	TEST_MODE_RESOURCE_DUPLICATE_DEEP,
	TEST_MODE_RESOURCE_DUPLICATE_DEEP_WITH_MODE,
	TEST_MODE_RESOURCE_DUPLICATE_FOR_LOCAL_SCENE,
	TEST_MODE_VARIANT_DUPLICATE_SHALLOW,
	TEST_MODE_VARIANT_DUPLICATE_DEEP,
	TEST_MODE_VARIANT_DUPLICATE_DEEP_WITH_MODE,
};

class DuplicateGuineaPigData : public Object {
	GDSOFTCLASS(DuplicateGuineaPigData, Object)

public:
	const Variant SENTINEL_1 = "A";
	const Variant SENTINEL_2 = 645;
	const Variant SENTINEL_3 = StringName("X");
	const Variant SENTINEL_4 = true;

	Ref<Resource> SUBRES_1 = memnew(Resource);
	Ref<Resource> SUBRES_2 = memnew(Resource);
	Ref<Resource> SUBRES_3 = memnew(Resource);
	Ref<Resource> SUBRES_SL_1 = memnew(Resource);
	Ref<Resource> SUBRES_SL_2 = memnew(Resource);
	Ref<Resource> SUBRES_SL_3 = memnew(Resource);

	Variant obj; // Variant helps with lifetime so duplicates pointing to the same don't try to double-free it.
	Array arr;
	Dictionary dict;
	Variant packed; // A PackedByteArray, but using Variant to be able to tell if the array is shared or not.
	Ref<Resource> subres;
	Ref<Resource> subres_sl;

	void set_defaults() {
		SUBRES_1->set_name("juan");
		SUBRES_2->set_name("you");
		SUBRES_3->set_name("tree");
		SUBRES_SL_1->set_name("maybe_scene_local");
		SUBRES_SL_2->set_name("perhaps_local_to_scene");
		SUBRES_SL_3->set_name("sometimes_locality_scenial");

		// To try some cases of internal and external.
		SUBRES_1->set_path_cache("");
		SUBRES_2->set_path_cache("local://hehe");
		SUBRES_3->set_path_cache("res://some.tscn::1");
		DEV_ASSERT(SUBRES_1->is_built_in());
		DEV_ASSERT(SUBRES_2->is_built_in());
		DEV_ASSERT(SUBRES_3->is_built_in());
		SUBRES_SL_1->set_path_cache("res://thing.scn");
		SUBRES_SL_2->set_path_cache("C:/not/really/possible/but/still/external");
		SUBRES_SL_3->set_path_cache("/this/neither");
		DEV_ASSERT(!SUBRES_SL_1->is_built_in());
		DEV_ASSERT(!SUBRES_SL_2->is_built_in());
		DEV_ASSERT(!SUBRES_SL_3->is_built_in());

		obj = memnew(Object);

		// Construct enough cases to test deep recursion involving resources;
		// we mix some primitive values with recurses nested in different ways,
		// acting as array values and dictionary keys and values, some of those
		// being marked as scene-local when for subcases where scene-local is relevant.

		arr.push_back(SENTINEL_1);
		arr.push_back(SUBRES_1);
		arr.push_back(SUBRES_SL_1);
		{
			Dictionary d;
			d[SENTINEL_2] = SENTINEL_3;
			d[SENTINEL_4] = SUBRES_2;
			d[SUBRES_3] = SUBRES_SL_2;
			d[SUBRES_SL_3] = SUBRES_1;
			arr.push_back(d);
		}

		dict[SENTINEL_4] = SENTINEL_1;
		dict[SENTINEL_2] = SUBRES_2;
		dict[SUBRES_3] = SUBRES_SL_1;
		dict[SUBRES_SL_2] = SUBRES_1;
		{
			Array a;
			a.push_back(SENTINEL_3);
			a.push_back(SUBRES_2);
			a.push_back(SUBRES_SL_3);
			dict[SENTINEL_4] = a;
		}

		packed = PackedByteArray{ 0xaa, 0xbb, 0xcc };

		subres = SUBRES_1;
		subres_sl = SUBRES_SL_1;
	}

	void verify_empty() const {
		CHECK(obj.get_type() == Variant::NIL);
		CHECK(arr.size() == 0);
		CHECK(dict.size() == 0);
		CHECK(packed.get_type() == Variant::NIL);
		CHECK(subres.is_null());
	}

	void verify_duplication(const DuplicateGuineaPigData *p_orig, uint32_t p_property_usage, TestDuplicateMode p_test_mode, ResourceDeepDuplicateMode p_deep_mode) const {
		if (!(p_property_usage & PROPERTY_USAGE_STORAGE)) {
			verify_empty();
			return;
		}

		// To see if each resource involved is copied once at most,
		// and then the reference to the duplicate reused.
		HashMap<Resource *, Resource *> duplicates;

		auto _verify_resource = [&](const Ref<Resource> &p_dupe_res, const Ref<Resource> &p_orig_res, bool p_is_property = false) {
			bool expect_true_copy = (p_test_mode == TEST_MODE_RESOURCE_DUPLICATE_DEEP && p_orig_res->is_built_in()) ||
					(p_test_mode == TEST_MODE_RESOURCE_DUPLICATE_DEEP_WITH_MODE && p_deep_mode == RESOURCE_DEEP_DUPLICATE_INTERNAL && p_orig_res->is_built_in()) ||
					(p_test_mode == TEST_MODE_RESOURCE_DUPLICATE_DEEP_WITH_MODE && p_deep_mode == RESOURCE_DEEP_DUPLICATE_ALL) ||
					(p_test_mode == TEST_MODE_RESOURCE_DUPLICATE_FOR_LOCAL_SCENE && p_orig_res->is_local_to_scene()) ||
					(p_test_mode == TEST_MODE_VARIANT_DUPLICATE_DEEP_WITH_MODE && p_deep_mode == RESOURCE_DEEP_DUPLICATE_INTERNAL && p_orig_res->is_built_in()) ||
					(p_test_mode == TEST_MODE_VARIANT_DUPLICATE_DEEP_WITH_MODE && p_deep_mode == RESOURCE_DEEP_DUPLICATE_ALL);

			if (expect_true_copy) {
				if (p_deep_mode == RESOURCE_DEEP_DUPLICATE_NONE) {
					expect_true_copy = false;
				} else if (p_deep_mode == RESOURCE_DEEP_DUPLICATE_INTERNAL) {
					expect_true_copy = p_orig_res->is_built_in();
				}
			}

			if (p_is_property) {
				if ((p_property_usage & PROPERTY_USAGE_ALWAYS_DUPLICATE)) {
					expect_true_copy = true;
				} else if ((p_property_usage & PROPERTY_USAGE_NEVER_DUPLICATE)) {
					expect_true_copy = false;
				}
			}

			if (expect_true_copy) {
				CHECK(p_dupe_res != p_orig_res);
				CHECK(p_dupe_res->get_name() == p_orig_res->get_name());
				if (duplicates.has(p_orig_res.ptr())) {
					CHECK(duplicates[p_orig_res.ptr()] == p_dupe_res.ptr());
				} else {
					duplicates[p_orig_res.ptr()] = p_dupe_res.ptr();
				}
			} else {
				CHECK(p_dupe_res == p_orig_res);
			}
		};

		std::function<void(const Variant &p_a, const Variant &p_b)> _verify_deep_copied_variants = [&](const Variant &p_a, const Variant &p_b) {
			CHECK(p_a.get_type() == p_b.get_type());
			const Ref<Resource> &res_a = p_a;
			const Ref<Resource> &res_b = p_b;
			if (res_a.is_valid()) {
				_verify_resource(res_a, res_b);
			} else if (p_a.get_type() == Variant::ARRAY) {
				const Array &arr_a = p_a;
				const Array &arr_b = p_b;
				CHECK(!arr_a.is_same_instance(arr_b));
				CHECK(arr_a.size() == arr_b.size());
				for (int i = 0; i < arr_a.size(); i++) {
					_verify_deep_copied_variants(arr_a[i], arr_b[i]);
				}
			} else if (p_a.get_type() == Variant::DICTIONARY) {
				const Dictionary &dict_a = p_a;
				const Dictionary &dict_b = p_b;
				CHECK(!dict_a.is_same_instance(dict_b));
				CHECK(dict_a.size() == dict_b.size());
				for (int i = 0; i < dict_a.size(); i++) {
					_verify_deep_copied_variants(dict_a.get_key_at_index(i), dict_b.get_key_at_index(i));
					_verify_deep_copied_variants(dict_a.get_value_at_index(i), dict_b.get_value_at_index(i));
				}
			} else {
				CHECK(p_a == p_b);
			}
		};

		CHECK(this != p_orig);

		CHECK((Object *)obj == (Object *)p_orig->obj);

		bool expect_true_copy = p_test_mode == TEST_MODE_RESOURCE_DUPLICATE_DEEP ||
				p_test_mode == TEST_MODE_RESOURCE_DUPLICATE_DEEP_WITH_MODE ||
				p_test_mode == TEST_MODE_RESOURCE_DUPLICATE_FOR_LOCAL_SCENE ||
				p_test_mode == TEST_MODE_VARIANT_DUPLICATE_DEEP ||
				p_test_mode == TEST_MODE_VARIANT_DUPLICATE_DEEP_WITH_MODE;
		if (expect_true_copy) {
			_verify_deep_copied_variants(arr, p_orig->arr);
			_verify_deep_copied_variants(dict, p_orig->dict);
			CHECK(!packed.identity_compare(p_orig->packed));
		} else {
			CHECK(arr.is_same_instance(p_orig->arr));
			CHECK(dict.is_same_instance(p_orig->dict));
			CHECK(packed.identity_compare(p_orig->packed));
		}

		_verify_resource(subres, p_orig->subres, true);
		_verify_resource(subres_sl, p_orig->subres_sl, true);
	}

	void enable_scene_local_subresources() {
		SUBRES_SL_1->set_local_to_scene(true);
		SUBRES_SL_2->set_local_to_scene(true);
		SUBRES_SL_3->set_local_to_scene(true);
	}

	virtual ~DuplicateGuineaPigData() {
		Object *obj_ptr = obj.get_validated_object();
		memdelete(obj_ptr);
	}
};

#define DEFINE_DUPLICATE_GUINEA_PIG(m_class_name, m_property_usage) \
	class m_class_name : public Resource { \
		GDCLASS(m_class_name, Resource) \
\
		DuplicateGuineaPigData data; \
\
	public: \
		void set_obj(Object *p_obj) { \
			data.obj = p_obj; \
		} \
		Object *get_obj() const { \
			return data.obj; \
		} \
\
		void set_arr(const Array &p_arr) { \
			data.arr = p_arr; \
		} \
		Array get_arr() const { \
			return data.arr; \
		} \
\
		void set_dict(const Dictionary &p_dict) { \
			data.dict = p_dict; \
		} \
		Dictionary get_dict() const { \
			return data.dict; \
		} \
\
		void set_packed(const Variant &p_packed) { \
			data.packed = p_packed; \
		} \
		Variant get_packed() const { \
			return data.packed; \
		} \
\
		void set_subres(const Ref<Resource> &p_subres) { \
			data.subres = p_subres; \
		} \
		Ref<Resource> get_subres() const { \
			return data.subres; \
		} \
\
		void set_subres_sl(const Ref<Resource> &p_subres) { \
			data.subres_sl = p_subres; \
		} \
		Ref<Resource> get_subres_sl() const { \
			return data.subres_sl; \
		} \
\
		void set_defaults() { \
			data.set_defaults(); \
		} \
\
		Object *get_data() { \
			return &data; \
		} \
\
		void verify_duplication(const Ref<Resource> &p_orig, int p_test_mode, int p_deep_mode) const { \
			const DuplicateGuineaPigData *orig_data = Object::cast_to<DuplicateGuineaPigData>(p_orig->call("get_data")); \
			data.verify_duplication(orig_data, m_property_usage, (TestDuplicateMode)p_test_mode, (ResourceDeepDuplicateMode)p_deep_mode); \
		} \
\
	protected: \
		static void _bind_methods() { \
			ClassDB::bind_method(D_METHOD("set_obj", "obj"), &m_class_name::set_obj); \
			ClassDB::bind_method(D_METHOD("get_obj"), &m_class_name::get_obj); \
\
			ClassDB::bind_method(D_METHOD("set_arr", "arr"), &m_class_name::set_arr); \
			ClassDB::bind_method(D_METHOD("get_arr"), &m_class_name::get_arr); \
\
			ClassDB::bind_method(D_METHOD("set_dict", "dict"), &m_class_name::set_dict); \
			ClassDB::bind_method(D_METHOD("get_dict"), &m_class_name::get_dict); \
\
			ClassDB::bind_method(D_METHOD("set_packed", "packed"), &m_class_name::set_packed); \
			ClassDB::bind_method(D_METHOD("get_packed"), &m_class_name::get_packed); \
\
			ClassDB::bind_method(D_METHOD("set_subres", "subres"), &m_class_name::set_subres); \
			ClassDB::bind_method(D_METHOD("get_subres"), &m_class_name::get_subres); \
\
			ClassDB::bind_method(D_METHOD("set_subres_sl", "subres"), &m_class_name::set_subres_sl); \
			ClassDB::bind_method(D_METHOD("get_subres_sl"), &m_class_name::get_subres_sl); \
\
			ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "obj", PROPERTY_HINT_NONE, "", m_property_usage), "set_obj", "get_obj"); \
			ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "arr", PROPERTY_HINT_NONE, "", m_property_usage), "set_arr", "get_arr"); \
			ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "dict", PROPERTY_HINT_NONE, "", m_property_usage), "set_dict", "get_dict"); \
			ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "packed", PROPERTY_HINT_NONE, "", m_property_usage), "set_packed", "get_packed"); \
			ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "subres", PROPERTY_HINT_NONE, "", m_property_usage), "set_subres", "get_subres"); \
			ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "subres_sl", PROPERTY_HINT_NONE, "", m_property_usage), "set_subres_sl", "get_subres_sl"); \
\
			ClassDB::bind_method(D_METHOD("set_defaults"), &m_class_name::set_defaults); \
			ClassDB::bind_method(D_METHOD("get_data"), &m_class_name::get_data); \
			ClassDB::bind_method(D_METHOD("verify_duplication", "orig", "test_mode", "deep_mode"), &m_class_name::verify_duplication); \
		} \
\
	public: \
		static Ref<m_class_name> register_and_instantiate() { \
			static bool registered = false; \
			if (!registered) { \
				GDREGISTER_CLASS(m_class_name); \
				registered = true; \
			} \
			return memnew(m_class_name); \
		} \
	};

DEFINE_DUPLICATE_GUINEA_PIG(DuplicateGuineaPig_None, PROPERTY_USAGE_NONE)
DEFINE_DUPLICATE_GUINEA_PIG(DuplicateGuineaPig_Always, PROPERTY_USAGE_ALWAYS_DUPLICATE)
DEFINE_DUPLICATE_GUINEA_PIG(DuplicateGuineaPig_Storage, PROPERTY_USAGE_STORAGE)
DEFINE_DUPLICATE_GUINEA_PIG(DuplicateGuineaPig_Storage_Always, (PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_ALWAYS_DUPLICATE))
DEFINE_DUPLICATE_GUINEA_PIG(DuplicateGuineaPig_Storage_Never, (PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_NEVER_DUPLICATE))

TEST_CASE("[Resource] Duplication") {
	auto _run_test = [](
							 TestDuplicateMode p_test_mode,
							 ResourceDeepDuplicateMode p_deep_mode,
							 Ref<Resource> (*p_duplicate_fn)(const Ref<Resource> &)) -> void {
		LocalVector<Ref<Resource>> resources = {
			DuplicateGuineaPig_None::register_and_instantiate(),
			DuplicateGuineaPig_Always::register_and_instantiate(),
			DuplicateGuineaPig_Storage::register_and_instantiate(),
			DuplicateGuineaPig_Storage_Always::register_and_instantiate(),
			DuplicateGuineaPig_Storage_Never::register_and_instantiate(),
		};

		for (const Ref<Resource> &orig : resources) {
			INFO(orig->get_class());

			orig->call("set_defaults");
			const Ref<Resource> &dupe = p_duplicate_fn(orig);
			dupe->call("verify_duplication", orig, p_test_mode, p_deep_mode);
		}
	};

	SUBCASE("Resource::duplicate(), shallow") {
		_run_test(
				TEST_MODE_RESOURCE_DUPLICATE_SHALLOW,
				RESOURCE_DEEP_DUPLICATE_MAX,
				[](const Ref<Resource> &p_res) -> Ref<Resource> {
					return p_res->duplicate(false);
				});
	}

	SUBCASE("Resource::duplicate(), deep") {
		_run_test(
				TEST_MODE_RESOURCE_DUPLICATE_DEEP,
				RESOURCE_DEEP_DUPLICATE_MAX,
				[](const Ref<Resource> &p_res) -> Ref<Resource> {
					return p_res->duplicate(true);
				});
	}

	SUBCASE("Resource::duplicate_deep()") {
		static int deep_mode = 0;
		for (deep_mode = 0; deep_mode < RESOURCE_DEEP_DUPLICATE_MAX; deep_mode++) {
			_run_test(
					TEST_MODE_RESOURCE_DUPLICATE_DEEP_WITH_MODE,
					(ResourceDeepDuplicateMode)deep_mode,
					[](const Ref<Resource> &p_res) -> Ref<Resource> {
						return p_res->duplicate_deep((ResourceDeepDuplicateMode)deep_mode);
					});
		}
	}

	SUBCASE("Resource::duplicate_for_local_scene()") {
		static int mark_main_as_local = 0;
		static int mark_some_subs_as_local = 0;
		for (mark_main_as_local = 0; mark_main_as_local < 2; ++mark_main_as_local) { // Whether main is local-to-scene shouldn't matter.
			for (mark_some_subs_as_local = 0; mark_some_subs_as_local < 2; ++mark_some_subs_as_local) {
				_run_test(
						TEST_MODE_RESOURCE_DUPLICATE_FOR_LOCAL_SCENE,
						RESOURCE_DEEP_DUPLICATE_MAX,
						[](const Ref<Resource> &p_res) -> Ref<Resource> {
							if (mark_main_as_local) {
								p_res->set_local_to_scene(true);
							}
							if (mark_some_subs_as_local) {
								Object::cast_to<DuplicateGuineaPigData>(p_res->call("get_data"))->enable_scene_local_subresources();
							}
							HashMap<Ref<Resource>, Ref<Resource>> remap_cache;
							Node fake_scene;
							return p_res->duplicate_for_local_scene(&fake_scene, remap_cache);
						});
			}
		}
	}

	SUBCASE("Variant::duplicate(), shallow") {
		_run_test(
				TEST_MODE_VARIANT_DUPLICATE_SHALLOW,
				RESOURCE_DEEP_DUPLICATE_MAX,
				[](const Ref<Resource> &p_res) -> Ref<Resource> {
					return Variant(p_res).duplicate(false);
				});
	}

	SUBCASE("Variant::duplicate(), deep") {
		_run_test(
				TEST_MODE_VARIANT_DUPLICATE_DEEP,
				RESOURCE_DEEP_DUPLICATE_MAX,
				[](const Ref<Resource> &p_res) -> Ref<Resource> {
					return Variant(p_res).duplicate(true);
				});
	}

	SUBCASE("Variant::duplicate_deep()") {
		static int deep_mode = 0;
		for (deep_mode = 0; deep_mode < RESOURCE_DEEP_DUPLICATE_MAX; deep_mode++) {
			_run_test(
					TEST_MODE_VARIANT_DUPLICATE_DEEP_WITH_MODE,
					(ResourceDeepDuplicateMode)deep_mode,
					[](const Ref<Resource> &p_res) -> Ref<Resource> {
						return Variant(p_res).duplicate_deep((ResourceDeepDuplicateMode)deep_mode);
					});
		}
	}

	SUBCASE("Via Variant, resource not being the root") {
		// Variant controls the deep copy, recursing until resources are found, and then
		// it's Resource who controls the deep copy from it onwards.
		// Therefore, we have to test if Variant is able to track unique duplicates across
		// multiple times Resource takes over.
		// Since the other test cases already prove Resource's mechanism to have at most
		// one duplicate per resource involved, the test for Variant is simple.

		Ref<Resource> res;
		res.instantiate();
		res->set_name("risi");
		Array a;
		a.push_back(res);
		{
			Dictionary d;
			d[res] = res;
			a.push_back(d);
		}

		Array dupe_a;
		Ref<Resource> dupe_res;

		SUBCASE("Variant::duplicate(), shallow") {
			dupe_a = Variant(a).duplicate(false);
			// Ensure it's referencing the original.
			dupe_res = dupe_a[0];
			CHECK(dupe_res == res);
		}
		SUBCASE("Variant::duplicate(), deep") {
			dupe_a = Variant(a).duplicate(true);
			// Ensure it's referencing the original.
			dupe_res = dupe_a[0];
			CHECK(dupe_res == res);
		}
		SUBCASE("Variant::duplicate_deep(), no resources") {
			dupe_a = Variant(a).duplicate_deep(RESOURCE_DEEP_DUPLICATE_NONE);
			// Ensure it's referencing the original.
			dupe_res = dupe_a[0];
			CHECK(dupe_res == res);
		}
		SUBCASE("Variant::duplicate_deep(), with resources") {
			dupe_a = Variant(a).duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL);
			// Ensure it's a copy.
			dupe_res = dupe_a[0];
			CHECK(dupe_res != res);
			CHECK(dupe_res->get_name() == "risi");

			// Ensure the map is already gone so we get new instances.
			Array dupe_a_2 = Variant(a).duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL);
			CHECK(dupe_a_2[0] != dupe_a[0]);
		}

		// Ensure all the usages are of the same resource.
		CHECK(((Dictionary)dupe_a[1]).get_key_at_index(0) == dupe_res);
		CHECK(((Dictionary)dupe_a[1]).get_value_at_index(0) == dupe_res);
	}
}

TEST_CASE("[Resource] Saving and loading") {
	Ref<Resource> resource = memnew(Resource);
	resource->set_name("Hello world");
	resource->set_meta("ExampleMetadata", Vector2i(40, 80));
	resource->set_meta("string", "The\nstring\nwith\nunnecessary\nline\n\t\\\nbreaks");
	Ref<Resource> child_resource = memnew(Resource);
	child_resource->set_name("I'm a child resource");
	resource->set_meta("other_resource", child_resource);
	const String save_path_binary = TestUtils::get_temp_path("resource.res");
	const String save_path_text = TestUtils::get_temp_path("resource.tres");
	ResourceSaver::save(resource, save_path_binary);
	ResourceSaver::save(resource, save_path_text);

	const Ref<Resource> &loaded_resource_binary = ResourceLoader::load(save_path_binary);
	CHECK_MESSAGE(
			loaded_resource_binary->get_name() == "Hello world",
			"The loaded resource name should be equal to the expected value.");
	CHECK_MESSAGE(
			loaded_resource_binary->get_meta("ExampleMetadata") == Vector2i(40, 80),
			"The loaded resource metadata should be equal to the expected value.");
	CHECK_MESSAGE(
			loaded_resource_binary->get_meta("string") == "The\nstring\nwith\nunnecessary\nline\n\t\\\nbreaks",
			"The loaded resource metadata should be equal to the expected value.");
	const Ref<Resource> &loaded_child_resource_binary = loaded_resource_binary->get_meta("other_resource");
	CHECK_MESSAGE(
			loaded_child_resource_binary->get_name() == "I'm a child resource",
			"The loaded child resource name should be equal to the expected value.");

	const Ref<Resource> &loaded_resource_text = ResourceLoader::load(save_path_text);
	CHECK_MESSAGE(
			loaded_resource_text->get_name() == "Hello world",
			"The loaded resource name should be equal to the expected value.");
	CHECK_MESSAGE(
			loaded_resource_text->get_meta("ExampleMetadata") == Vector2i(40, 80),
			"The loaded resource metadata should be equal to the expected value.");
	CHECK_MESSAGE(
			loaded_resource_text->get_meta("string") == "The\nstring\nwith\nunnecessary\nline\n\t\\\nbreaks",
			"The loaded resource metadata should be equal to the expected value.");
	const Ref<Resource> &loaded_child_resource_text = loaded_resource_text->get_meta("other_resource");
	CHECK_MESSAGE(
			loaded_child_resource_text->get_name() == "I'm a child resource",
			"The loaded child resource name should be equal to the expected value.");
}

class ChangedConnectionTestResource : public Resource {
	GDCLASS(ChangedConnectionTestResource, Resource)

	Ref<Resource> child;

	void _child_changed() {}

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_child", "child"), &ChangedConnectionTestResource::set_child);
		ClassDB::bind_method(D_METHOD("get_child"), &ChangedConnectionTestResource::get_child);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "child", PROPERTY_HINT_RESOURCE_TYPE, "Resource"), "set_child", "get_child");
	}

public:
	void set_child(const Ref<Resource> &p_child) {
		child = p_child;
		if (child.is_valid()) {
			child->connect_changed(callable_mp(this, &ChangedConnectionTestResource::_child_changed));
		}
	}

	Ref<Resource> get_child() const {
		return child;
	}

	int get_child_connection_count() const {
		if (child.is_null()) {
			return 0;
		}
		List<Connection> changed_connections;
		child->get_signal_connection_list(CoreStringName(changed), &changed_connections);
		return changed_connections.size();
	}
};

struct ChangedConnectionTestData {
	String path;
	Ref<Resource> resources[8];
};

static void changed_connection_test_load(void *p_userdata, uint32_t p_index) {
	ChangedConnectionTestData *data = static_cast<ChangedConnectionTestData *>(p_userdata);
	data->resources[p_index] = ResourceLoader::load(data->path);
}

static String changed_connection_test_save(const String &p_file) {
	if (!ClassDB::class_exists("ChangedConnectionTestResource")) {
		GDREGISTER_CLASS(ChangedConnectionTestResource);
	}
	Ref<ChangedConnectionTestResource> resource = memnew(ChangedConnectionTestResource);
	resource->set_child(memnew(Resource));
	const String path = TestUtils::get_temp_path(p_file);
	ResourceSaver::save(resource, path);
	return path;
}

TEST_CASE("[Resource] Loading in a WorkerThreadPool task while the main thread does not flush its message queue") {
	ChangedConnectionTestData data;
	data.path = changed_connection_test_save("changed_connection.tres");

	WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_native_group_task(&changed_connection_test_load, &data, 1, -1, true);
	// This stands for a main thread that waits for the task, but with a time limit.
	uint64_t start = OS::get_singleton()->get_ticks_msec();
	while (!WorkerThreadPool::get_singleton()->is_group_task_completed(group) && OS::get_singleton()->get_ticks_msec() - start < 10000) {
		OS::get_singleton()->delay_usec(1000);
	}
	bool completed = WorkerThreadPool::get_singleton()->is_group_task_completed(group);
	CHECK_MESSAGE(completed, "The load should end without the main thread flushing its message queue.");
	if (!completed) {
		// The load waits for the message queue of the main thread.
		while (!WorkerThreadPool::get_singleton()->is_group_task_completed(group)) {
			MessageQueue::get_main_singleton()->flush();
			OS::get_singleton()->delay_usec(1000);
		}
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);

	Ref<ChangedConnectionTestResource> loaded = data.resources[0];
	REQUIRE(loaded.is_valid());
	CHECK_MESSAGE(loaded->get_child_connection_count() == 1, "The connection made during the load should exist when the load returns.");
}

TEST_CASE("[Resource] Loading the same resource in several WorkerThreadPool tasks at once") {
	ErrorDetector error_detector;
	bool connected_once = true;
	bool same_resource = true;
	for (int i = 0; i < 200; i++) {
		ChangedConnectionTestData data;
		// A new path each time, so that no load finds the resource in the cache.
		data.path = changed_connection_test_save(vformat("changed_connection_%d.tres", i));

		WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_native_group_task(&changed_connection_test_load, &data, 8, -1, true);
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);

		Ref<ChangedConnectionTestResource> loaded = data.resources[0];
		REQUIRE(loaded.is_valid());
		connected_once = connected_once && loaded->get_child_connection_count() == 1;
		for (int j = 1; j < 8; j++) {
			same_resource = same_resource && data.resources[j] == loaded;
		}
	}
	CHECK_MESSAGE(connected_once, "The connection made during the load should exist once.");
	CHECK_MESSAGE(same_resource, "Every task should get the same resource.");
	CHECK_MESSAGE(!error_detector.has_error, "No load should print an error.");
}

struct SharedDependencyTestData {
	String paths[8];
	Ref<Resource> resources[8];
};

static void shared_dependency_test_load(void *p_userdata) {
	// Every task finds the next path, so that the tasks need no data of their own.
	static SafeNumeric<uint32_t> next;
	SharedDependencyTestData *data = static_cast<SharedDependencyTestData *>(p_userdata);
	const uint32_t index = next.postincrement() % 8;
	data->resources[index] = ResourceLoader::load(data->paths[index]);
}

TEST_CASE("[Resource] Waiting for WorkerThreadPool tasks that loaded resources with a shared dependency") {
	if (!ClassDB::class_exists("ChangedConnectionTestResource")) {
		GDREGISTER_CLASS(ChangedConnectionTestResource);
	}
	ErrorDetector error_detector;
	bool all_waited = true;
	bool all_loaded = true;
	for (int i = 0; i < 200; i++) {
		// New paths each time, so that no load finds a resource in the cache.
		Ref<Resource> shared = memnew(Resource);
		const String shared_path = TestUtils::get_temp_path(vformat("shared_dependency_%d.tres", i));
		ResourceSaver::save(shared, shared_path);
		shared->set_path(shared_path); // Makes it an external resource of the ones below.
		SharedDependencyTestData data;
		for (int j = 0; j < 8; j++) {
			Ref<ChangedConnectionTestResource> resource = memnew(ChangedConnectionTestResource);
			resource->set_child(shared);
			data.paths[j] = TestUtils::get_temp_path(vformat("shared_dependency_%d_%d.tres", i, j));
			ResourceSaver::save(resource, data.paths[j]);
		}
		shared.unref();

		WorkerThreadPool::TaskID tasks[8];
		for (int j = 0; j < 8; j++) {
			tasks[j] = WorkerThreadPool::get_singleton()->add_native_task(&shared_dependency_test_load, &data, true);
		}
		for (int j = 0; j < 8; j++) {
			// The loader must not have waited for a task that it did not create, as that removes the task.
			all_waited = all_waited && WorkerThreadPool::get_singleton()->wait_for_task_completion(tasks[j]) == OK;
		}
		for (int j = 0; j < 8; j++) {
			all_loaded = all_loaded && data.resources[j].is_valid();
		}
	}
	CHECK_MESSAGE(all_waited, "Every task should still be known to the pool when its owner waits for it.");
	CHECK_MESSAGE(all_loaded, "Every task should have loaded its resource.");
	CHECK_MESSAGE(!error_detector.has_error, "No load or wait should print an error.");
}

// A loader whose loads stay inside load() until the test lets them go on.
class GatedTestLoader : public ResourceFormatLoader {
	GDSOFTCLASS(GatedTestLoader, ResourceFormatLoader);

public:
	SafeNumeric<uint32_t> load_count;
	Semaphore gate;

	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override {
		load_count.increment();
		gate.wait();
		if (r_error) {
			*r_error = OK;
		}
		return memnew(Resource);
	}
	virtual void get_recognized_extensions(List<String> *p_extensions) const override {
		p_extensions->push_back("gated_test");
	}
	virtual bool handles_type(const String &p_type) const override {
		return p_type == "Resource";
	}
	virtual String get_resource_type(const String &p_path) const override {
		return p_path.has_extension("gated_test") ? "Resource" : "";
	}
};

struct BusyPoolTestData {
	SafeNumeric<uint32_t> started;
	Semaphore release;
};

static void busy_pool_test_task(void *p_userdata) {
	BusyPoolTestData *data = static_cast<BusyPoolTestData *>(p_userdata);
	data->started.increment();
	data->release.wait();
}

struct OutsideThreadLoadTestData {
	String path;
	Ref<Resource> resource;
};

static void outside_thread_test_load(void *p_userdata) {
	OutsideThreadLoadTestData *data = static_cast<OutsideThreadLoadTestData *>(p_userdata);
	data->resource = ResourceLoader::load(data->path);
}

TEST_CASE("[Resource] Two threads outside the WorkerThreadPool loading a resource whose threaded load has not started") {
	Ref<GatedTestLoader> loader = memnew(GatedTestLoader);
	ResourceLoader::add_resource_format_loader(loader);
	const String path = "res://two_outside_threads.gated_test";

	// Keep every pool thread busy, so that the task of the threaded load stays in the queue.
	BusyPoolTestData busy;
	LocalVector<WorkerThreadPool::TaskID> busy_tasks;
	const uint32_t pool_threads = WorkerThreadPool::get_singleton()->get_thread_count();
	for (uint32_t i = 0; i < pool_threads; i++) {
		busy_tasks.push_back(WorkerThreadPool::get_singleton()->add_native_task(&busy_pool_test_task, &busy, true));
	}
	while (busy.started.get() < pool_threads) {
		OS::get_singleton()->delay_usec(1000);
	}

	CHECK(ResourceLoader::load_threaded_request(path) == OK);

	OutsideThreadLoadTestData data[2];
	Thread threads[2];
	data[0].path = path;
	data[1].path = path;
	threads[0].start(&outside_thread_test_load, &data[0]);
	while (loader->load_count.get() == 0) {
		OS::get_singleton()->delay_usec(1000);
	}
	// The first thread is inside the load now. The second one has to wait for it.
	threads[1].start(&outside_thread_test_load, &data[1]);
	OS::get_singleton()->delay_usec(200000);
	const uint32_t load_count = loader->load_count.get();

	loader->gate.post(2);
	threads[0].wait_to_finish();
	threads[1].wait_to_finish();
	busy.release.post(pool_threads);
	for (const WorkerThreadPool::TaskID &task : busy_tasks) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
	}
	Ref<Resource> requested = ResourceLoader::load_threaded_get(path);

	CHECK_MESSAGE(load_count == 1, "The resource should be loaded by one thread only.");
	CHECK_MESSAGE(data[0].resource.is_valid(), "The first thread should get the resource.");
	CHECK_MESSAGE(data[0].resource == data[1].resource, "Both threads should get the same resource.");
	CHECK_MESSAGE(data[0].resource == requested, "The threaded load should give the same resource.");

	ResourceLoader::remove_resource_format_loader(loader);
}

// A loader for three resources that depend on each other in a cycle. Each load waits at a gate first,
// so that the test decides in which order the threads start to wait for each other.
class CycleTestLoader : public ResourceFormatLoader {
	GDSOFTCLASS(CycleTestLoader, ResourceFormatLoader);

public:
	String paths[3];
	String dependencies[3];
	int thread_indices[3] = { -1, -1, -1 };
	SafeNumeric<uint32_t> load_counts[3];
	SafeNumeric<uint32_t> entered;
	Semaphore gates[3];

	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override {
		if (r_error) {
			*r_error = OK;
		}
		for (int i = 0; i < 3; i++) {
			if (p_path == paths[i]) {
				if (load_counts[i].postincrement() == 0) {
					thread_indices[i] = WorkerThreadPool::get_singleton()->get_thread_index();
					entered.increment();
				}
				gates[i].wait();
				// The load that closes the cycle gets no resource here, which is fine.
				ResourceLoader::load(dependencies[i]);
				break;
			}
		}
		return memnew(Resource);
	}
	virtual void get_recognized_extensions(List<String> *p_extensions) const override {
		p_extensions->push_back("cycle_test");
	}
	virtual bool handles_type(const String &p_type) const override {
		return p_type == "Resource";
	}
	virtual String get_resource_type(const String &p_path) const override {
		return p_path.has_extension("cycle_test") ? "Resource" : "";
	}
};

static bool cycle_test_wait_for_cache(const CycleTestLoader *p_loader, uint32_t p_msec) {
	const uint64_t end = OS::get_singleton()->get_ticks_msec() + p_msec;
	while (OS::get_singleton()->get_ticks_msec() < end) {
		if (ResourceCache::has(p_loader->paths[0]) && ResourceCache::has(p_loader->paths[1]) && ResourceCache::has(p_loader->paths[2])) {
			return true;
		}
		OS::get_singleton()->delay_usec(1000);
	}
	return false;
}

TEST_CASE("[Resource] Threaded loads of three resources that depend on each other in a cycle") {
	if (WorkerThreadPool::get_singleton()->get_thread_count() < 3) {
		return;
	}
	Ref<CycleTestLoader> loader = memnew(CycleTestLoader);
	ResourceLoader::add_resource_format_loader(loader);
	for (int i = 0; i < 3; i++) {
		loader->paths[i] = vformat("res://cycle_%d.cycle_test", i);
		CHECK(ResourceLoader::load_threaded_request(loader->paths[i]) == OK);
	}
	while (loader->entered.get() < 3) {
		OS::get_singleton()->delay_usec(1000);
	}

	// Only the waiting thread with the lowest index breaks a cycle. Let that one start to wait
	// when the cycle is not closed yet: "first" waits for "second", which waits for "third".
	int first = 0;
	for (int i = 1; i < 3; i++) {
		if (loader->thread_indices[i] < loader->thread_indices[first]) {
			first = i;
		}
	}
	const int second = (first + 1) % 3;
	const int third = (first + 2) % 3;
	loader->dependencies[first] = loader->paths[second];
	loader->dependencies[second] = loader->paths[third];
	loader->dependencies[third] = loader->paths[first];

	// The loads are run again by the thread that breaks the cycle, so the gates stay open.
	loader->gates[second].post(100);
	OS::get_singleton()->delay_usec(100000);
	loader->gates[first].post(100);
	OS::get_singleton()->delay_usec(100000);
	// This one closes the cycle.
	loader->gates[third].post(100);

	const bool finished = cycle_test_wait_for_cache(loader.ptr(), 5000);
	if (!finished) {
		// The end of any other load wakes the waiting threads, so that the test can end.
		Ref<Resource> other = memnew(Resource);
		const String other_path = TestUtils::get_temp_path("cycle_other.tres");
		ResourceSaver::save(other, other_path);
		other = ResourceLoader::load(other_path);
		REQUIRE(cycle_test_wait_for_cache(loader.ptr(), 5000));
	}
	OS::get_singleton()->delay_usec(100000);
	for (int i = 0; i < 3; i++) {
		CHECK(ResourceLoader::load_threaded_get(loader->paths[i]).is_valid());
	}
	CHECK_MESSAGE(finished, "The loads should finish without another load that wakes the threads.");

	ResourceLoader::remove_resource_format_loader(loader);
}

struct ThreadedGetTestData {
	String path;
	Ref<Resource> resource;
	Error error = FAILED;
	SafeFlag done;
};

static void threaded_get_test_get(void *p_userdata) {
	ThreadedGetTestData *data = static_cast<ThreadedGetTestData *>(p_userdata);
	data->resource = ResourceLoader::load_threaded_get(data->path, &data->error);
	data->done.set();
}

TEST_CASE("[Resource] Getting a threaded load that ignores the cache while another load of the path runs") {
	Ref<GatedTestLoader> loader = memnew(GatedTestLoader);
	ResourceLoader::add_resource_format_loader(loader);
	const String path = "res://ignore_cache.gated_test";

	// The first load of the path, held inside the loader.
	OutsideThreadLoadTestData first;
	first.path = path;
	Thread first_thread;
	first_thread.start(&outside_thread_test_load, &first);
	while (loader->load_count.get() < 1) {
		OS::get_singleton()->delay_usec(1000);
	}
	// A second load of the same path that must not share the first one, held as well.
	CHECK(ResourceLoader::load_threaded_request(path, "", false, ResourceFormatLoader::CACHE_MODE_IGNORE) == OK);
	while (loader->load_count.get() < 2) {
		OS::get_singleton()->delay_usec(1000);
	}

	ThreadedGetTestData get;
	get.path = path;
	Thread get_thread;
	get_thread.start(&threaded_get_test_get, &get);
	OS::get_singleton()->delay_usec(200000);
	const bool returned_early = get.done.is_set();

	loader->gate.post(2);
	first_thread.wait_to_finish();
	get_thread.wait_to_finish();

	CHECK_MESSAGE(!returned_early, "load_threaded_get() should wait for the load to finish.");
	CHECK_MESSAGE(get.error == OK, "The load should succeed.");
	CHECK_MESSAGE(get.resource.is_valid(), "load_threaded_get() should return the resource.");
	CHECK_MESSAGE(get.resource != first.resource, "A load that ignores the cache should give its own resource.");
	CHECK_MESSAGE(loader->load_count.get() == 2, "Each of the two loads should run once.");

	// Let the pool task of the second load end before the loader goes away.
	OS::get_singleton()->delay_usec(100000);
	ResourceLoader::remove_resource_format_loader(loader);
}

// A loader for a cycle that goes through a load that ignores the cache: that load of "ignored" needs
// "other", and "other" gets the ignoring load with load_threaded_get().
class IgnoredCycleTestLoader : public ResourceFormatLoader {
	GDSOFTCLASS(IgnoredCycleTestLoader, ResourceFormatLoader);

public:
	String ignored_path;
	String other_path;
	SafeNumeric<uint32_t> ignored_loads;
	SafeNumeric<uint32_t> entered;
	int ignored_thread_index = -1;
	int other_thread_index = -1;
	Semaphore first_gate;
	Semaphore ignored_gate;
	Semaphore other_gate;

	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override {
		if (r_error) {
			*r_error = OK;
		}
		if (p_path == ignored_path) {
			const uint32_t index = ignored_loads.postincrement();
			if (index == 0) {
				// The plain load, which only makes the next load of the path an unregistered one.
				entered.increment();
				first_gate.wait();
			} else {
				if (index == 1) {
					ignored_thread_index = WorkerThreadPool::get_singleton()->get_thread_index();
					entered.increment();
				}
				ignored_gate.wait();
				ResourceLoader::load(other_path);
			}
		} else {
			other_thread_index = WorkerThreadPool::get_singleton()->get_thread_index();
			entered.increment();
			other_gate.wait();
			ResourceLoader::load_threaded_get(ignored_path);
		}
		return memnew(Resource);
	}
	virtual void get_recognized_extensions(List<String> *p_extensions) const override {
		p_extensions->push_back("ignored_cycle_test");
	}
	virtual bool handles_type(const String &p_type) const override {
		return p_type == "Resource";
	}
	virtual String get_resource_type(const String &p_path) const override {
		return p_path.has_extension("ignored_cycle_test") ? "Resource" : "";
	}
};

TEST_CASE("[Resource] Threaded loads in a cycle that goes through a load that ignores the cache") {
	if (WorkerThreadPool::get_singleton()->get_thread_count() < 2) {
		return;
	}
	bool finished = true;
	bool right_order_seen = false;
	// The thread that waits for the ignoring load has to break the cycle even if its index is not the
	// lowest. Which threads run the loads is up to the pool, so try until that order comes up.
	for (int i = 0; i < 20 && finished && !right_order_seen; i++) {
		Ref<IgnoredCycleTestLoader> loader = memnew(IgnoredCycleTestLoader);
		ResourceLoader::add_resource_format_loader(loader);
		loader->ignored_path = vformat("res://ignored_%d.ignored_cycle_test", i);
		loader->other_path = vformat("res://other_%d.ignored_cycle_test", i);

		OutsideThreadLoadTestData first;
		first.path = loader->ignored_path;
		Thread first_thread;
		first_thread.start(&outside_thread_test_load, &first);
		while (loader->entered.get() < 1) {
			OS::get_singleton()->delay_usec(1000);
		}
		CHECK(ResourceLoader::load_threaded_request(loader->ignored_path, "", false, ResourceFormatLoader::CACHE_MODE_IGNORE) == OK);
		while (loader->entered.get() < 2) {
			OS::get_singleton()->delay_usec(1000);
		}
		CHECK(ResourceLoader::load_threaded_request(loader->other_path) == OK);
		while (loader->entered.get() < 3) {
			OS::get_singleton()->delay_usec(1000);
		}
		right_order_seen = loader->ignored_thread_index < loader->other_thread_index;

		// The ignoring load starts to wait for the other one, which then closes the cycle.
		loader->ignored_gate.post(100);
		OS::get_singleton()->delay_usec(50000);
		loader->other_gate.post(100);

		finished = false;
		const uint64_t end = OS::get_singleton()->get_ticks_msec() + 10000;
		while (!finished && OS::get_singleton()->get_ticks_msec() < end) {
			finished = ResourceLoader::load_threaded_get_status(loader->other_path) == ResourceLoader::THREAD_LOAD_LOADED;
			OS::get_singleton()->delay_usec(1000);
		}
		// Nothing can end the loads if they stand still, so the test can only give up then.
		REQUIRE_MESSAGE(finished, "The loads should finish.");
		CHECK(ResourceLoader::load_threaded_get(loader->other_path).is_valid());

		loader->first_gate.post();
		first_thread.wait_to_finish();
		OS::get_singleton()->delay_usec(50000);
		ResourceLoader::remove_resource_format_loader(loader);
	}
	CHECK_MESSAGE(right_order_seen, "The load that ignores the cache should have run on the thread with the lower index once.");
}

TEST_CASE("[Resource] Loading resources that depend on each other with the cache ignored") {
	if (!ClassDB::class_exists("ChangedConnectionTestResource")) {
		GDREGISTER_CLASS(ChangedConnectionTestResource);
	}
	const char *extensions[2] = { "tres", "res" };
	for (int i = 0; i < 2; i++) {
		const String path_a = TestUtils::get_temp_path(vformat("ignore_deep_cycle_a.%s", extensions[i]));
		const String path_b = TestUtils::get_temp_path(vformat("ignore_deep_cycle_b.%s", extensions[i]));
		const String path_c = TestUtils::get_temp_path(vformat("ignore_deep_cycle_c.%s", extensions[i]));
		{
			Ref<ChangedConnectionTestResource> a = memnew(ChangedConnectionTestResource);
			Ref<ChangedConnectionTestResource> b = memnew(ChangedConnectionTestResource);
			Ref<ChangedConnectionTestResource> c = memnew(ChangedConnectionTestResource);
			a->set_path(path_a);
			b->set_path(path_b);
			a->set_child(b);
			b->set_child(a);
			ResourceSaver::save(a, path_a);
			ResourceSaver::save(b, path_b);
			// Not part of the cycle: "c" only refers to a resource without dependencies.
			b->set_child(Ref<Resource>());
			ResourceSaver::save(b, path_b + ".plain." + extensions[i]);
			b->set_path(path_b + ".plain." + extensions[i]);
			c->set_child(b);
			ResourceSaver::save(c, path_c);
			a->set_child(Ref<Resource>());
		}

		Error error = OK;
		Ref<ChangedConnectionTestResource> plain = ResourceLoader::load(path_c, "", ResourceFormatLoader::CACHE_MODE_IGNORE_DEEP, &error);
		CHECK_MESSAGE(plain.is_valid(), "A resource without a cycle should load with the cache ignored.");
		CHECK_MESSAGE((plain.is_valid() && plain->get_child().is_valid()), "Its dependency should load as well.");

		// This used to load the two files in turn until the stack was used up.
		ERR_PRINT_OFF;
		Ref<Resource> cyclic = ResourceLoader::load(path_a, "", ResourceFormatLoader::CACHE_MODE_IGNORE_DEEP, &error);
		ERR_PRINT_ON;
		CHECK_MESSAGE(cyclic.is_null(), "A resource that depends on itself should fail to load with the cache ignored, as with the other cache modes.");
		CHECK_MESSAGE(error != OK, "The load should report an error.");
	}
}

TEST_CASE("[Resource] Breaking circular references on save") {
	Ref<Resource> resource_a = memnew(Resource);
	resource_a->set_name("A");
	Ref<Resource> resource_b = memnew(Resource);
	resource_b->set_name("B");
	Ref<Resource> resource_c = memnew(Resource);
	resource_c->set_name("C");
	resource_a->set_meta("next", resource_b);
	resource_b->set_meta("next", resource_c);
	resource_c->set_meta("next", resource_b);

	const String save_path_binary = TestUtils::get_temp_path("resource.res");
	const String save_path_text = TestUtils::get_temp_path("resource.tres");
	ResourceSaver::save(resource_a, save_path_binary);
	// Suppress expected errors caused by the resources above being uncached.
	ERR_PRINT_OFF;
	ResourceSaver::save(resource_a, save_path_text);

	const Ref<Resource> &loaded_resource_a_binary = ResourceLoader::load(save_path_binary);
	ERR_PRINT_ON;
	CHECK_MESSAGE(
			loaded_resource_a_binary->get_name() == "A",
			"The loaded resource name should be equal to the expected value.");
	const Ref<Resource> &loaded_resource_b_binary = loaded_resource_a_binary->get_meta("next");
	CHECK_MESSAGE(
			loaded_resource_b_binary->get_name() == "B",
			"The loaded child resource name should be equal to the expected value.");
	const Ref<Resource> &loaded_resource_c_binary = loaded_resource_b_binary->get_meta("next");
	CHECK_MESSAGE(
			loaded_resource_c_binary->get_name() == "C",
			"The loaded child resource name should be equal to the expected value.");
	CHECK_MESSAGE(
			!loaded_resource_c_binary->has_meta("next"),
			"The loaded child resource circular reference should be NULL.");

	const Ref<Resource> &loaded_resource_a_text = ResourceLoader::load(save_path_text);
	CHECK_MESSAGE(
			loaded_resource_a_text->get_name() == "A",
			"The loaded resource name should be equal to the expected value.");
	const Ref<Resource> &loaded_resource_b_text = loaded_resource_a_text->get_meta("next");
	CHECK_MESSAGE(
			loaded_resource_b_text->get_name() == "B",
			"The loaded child resource name should be equal to the expected value.");
	const Ref<Resource> &loaded_resource_c_text = loaded_resource_b_text->get_meta("next");
	CHECK_MESSAGE(
			loaded_resource_c_text->get_name() == "C",
			"The loaded child resource name should be equal to the expected value.");
	CHECK_MESSAGE(
			!loaded_resource_c_text->has_meta("next"),
			"The loaded child resource circular reference should be NULL.");

	// Break circular reference to avoid memory leak
	resource_c->remove_meta("next");
}

} // namespace TestResource
