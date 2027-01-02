/**************************************************************************/
/*  test_skeleton_3d.cpp                                                  */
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

TEST_FORCE_LINK(test_skeleton_3d)

#ifndef _3D_DISABLED

#include "core/object/callable_mp.h"
#include "scene/3d/physics/physical_bone_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/3d/skeleton_modifier_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"

namespace TestSkeleton3D {

class TestSkeletonModifier : public SkeletonModifier3D {
	GDCLASS(TestSkeletonModifier, SkeletonModifier3D);

public:
	Vector3 modified_position;
	Vector3 position_seen_in_update;
	int runs = 0;

	void skeleton_updated() {
		position_seen_in_update = get_skeleton()->get_bone_pose_position(0);
	}

protected:
	virtual void _process_modification(double p_delta) override {
		runs++;
		get_skeleton()->set_bone_pose_position(0, modified_position);
	}
};

class TestSkeletonObserver : public Object {
	GDCLASS(TestSkeletonObserver, Object);

public:
	Skeleton3D *skeleton = nullptr;
	Vector3 position_seen_in_update;
	Vector3 position_set_in_update;
	bool set_position = false;

	void skeleton_updated() {
		position_seen_in_update = skeleton->get_bone_pose_position(0);
		if (set_position) {
			skeleton->set_bone_pose_position(0, Vector3(9, 0, 0));
			position_set_in_update = skeleton->get_bone_global_pose(0).origin;
		}
	}
};

static Skeleton3D *_create_skeleton_with_modifier(const Vector3 &p_position, const Vector3 &p_modified_position, TestSkeletonModifier *&r_modifier) {
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->add_bone("root");
	skeleton->set_bone_rest(0, Transform3D());
	SceneTree::get_singleton()->get_root()->add_child(skeleton);
	r_modifier = memnew(TestSkeletonModifier);
	r_modifier->modified_position = p_modified_position;
	skeleton->add_child(r_modifier);
	skeleton->connect(SceneStringName(skeleton_updated), callable_mp(r_modifier, &TestSkeletonModifier::skeleton_updated));
	skeleton->set_bone_pose_position(0, p_position);
	return skeleton;
}

TEST_CASE("[Skeleton3D] Test per-bone meta") {
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->add_bone("root");
	skeleton->set_bone_rest(0, Transform3D());

	// Adding meta to bone.
	skeleton->set_bone_meta(0, "key1", "value1");
	skeleton->set_bone_meta(0, "key2", 12345);
	CHECK_MESSAGE(skeleton->get_bone_meta(0, "key1") == "value1", "Bone meta missing.");
	CHECK_MESSAGE(skeleton->get_bone_meta(0, "key2") == Variant(12345), "Bone meta missing.");

	// Rename bone and check if meta persists.
	skeleton->set_bone_name(0, "renamed_root");
	CHECK_MESSAGE(skeleton->get_bone_meta(0, "key1") == "value1", "Bone meta missing.");
	CHECK_MESSAGE(skeleton->get_bone_meta(0, "key2") == Variant(12345), "Bone meta missing.");

	// Retrieve list of keys.
	List<StringName> keys;
	skeleton->get_bone_meta_list(0, &keys);
	CHECK_MESSAGE(keys.size() == 2, "Wrong number of bone meta keys.");
	CHECK_MESSAGE(keys.find("key1"), "key1 not found in bone meta list");
	CHECK_MESSAGE(keys.find("key2"), "key2 not found in bone meta list");

	// Removing meta.
	skeleton->set_bone_meta(0, "key1", Variant());
	skeleton->set_bone_meta(0, "key2", Variant());
	CHECK_MESSAGE(!skeleton->has_bone_meta(0, "key1"), "Bone meta key1 should be deleted.");
	CHECK_MESSAGE(!skeleton->has_bone_meta(0, "key2"), "Bone meta key2 should be deleted.");
	List<StringName> should_be_empty_keys;
	skeleton->get_bone_meta_list(0, &should_be_empty_keys);
	CHECK_MESSAGE(should_be_empty_keys.size() == 0, "Wrong number of bone meta keys.");

	// Deleting non-existing key should succeed.
	skeleton->set_bone_meta(0, "non-existing-key", Variant());
	memdelete(skeleton);
}

#ifndef DISABLE_DEPRECATED
TEST_CASE("[SceneTree][Skeleton3D] Global pose without overrides") {
	Skeleton3D *skeleton = memnew(Skeleton3D);
	SceneTree::get_singleton()->get_root()->add_child(skeleton);
	skeleton->add_bone("root");
	skeleton->add_bone("child");
	skeleton->add_bone("tip");
	skeleton->set_bone_parent(1, 0);
	skeleton->set_bone_parent(2, 1);
	for (int i = 0; i < 3; i++) {
		skeleton->set_bone_rest(i, Transform3D());
	}
	skeleton->set_bone_pose_position(0, Vector3(1, 0, 0));
	skeleton->set_bone_pose_position(1, Vector3(0, 2, 0));
	skeleton->set_bone_pose_position(2, Vector3(0, 0, 3));

	// Without any override it is the global pose.
	CHECK(skeleton->get_bone_global_pose_no_override(2).origin.is_equal_approx(Vector3(1, 2, 3)));

	// The first override must leave valid values for all bones, also for those it does not make dirty.
	skeleton->set_bone_global_pose_override(1, Transform3D(Basis(), Vector3(10, 0, 0)), 1.0, true);
	CHECK(skeleton->get_bone_global_pose(1).origin.is_equal_approx(Vector3(10, 0, 0)));
	CHECK(skeleton->get_bone_global_pose(2).origin.is_equal_approx(Vector3(10, 0, 3)));
	CHECK(skeleton->get_bone_global_pose_no_override(0).origin.is_equal_approx(Vector3(1, 0, 0)));
	CHECK(skeleton->get_bone_global_pose_no_override(1).origin.is_equal_approx(Vector3(1, 2, 0)));
	CHECK(skeleton->get_bone_global_pose_no_override(2).origin.is_equal_approx(Vector3(1, 2, 3)));

	// It follows later pose changes, also when the global pose of the bone alone is updated first.
	skeleton->set_bone_pose_position(0, Vector3(2, 0, 0));
	CHECK(skeleton->get_bone_global_pose(2).origin.is_equal_approx(Vector3(10, 0, 3)));
	CHECK(skeleton->get_bone_global_pose_no_override(2).origin.is_equal_approx(Vector3(2, 2, 3)));

	skeleton->clear_bones_global_pose_override();
	CHECK(skeleton->get_bone_global_pose(2).origin.is_equal_approx(Vector3(2, 2, 3)));
	CHECK(skeleton->get_bone_global_pose_no_override(2).origin.is_equal_approx(Vector3(2, 2, 3)));

	memdelete(skeleton);
}
#endif // DISABLE_DEPRECATED

TEST_CASE("[SceneTree][Skeleton3D] Poses are restored after modifiers") {
	TestSkeletonModifier *modifier_a = nullptr;
	TestSkeletonModifier *modifier_b = nullptr;
	Skeleton3D *skeleton_a = _create_skeleton_with_modifier(Vector3(1, 0, 0), Vector3(5, 0, 0), modifier_a);
	Skeleton3D *skeleton_b = _create_skeleton_with_modifier(Vector3(2, 0, 0), Vector3(7, 0, 0), modifier_b);

	SUBCASE("Active modifiers of several skeletons change the pose only during the update") {
		SceneTree::get_singleton()->process(0);
		CHECK(modifier_a->runs > 0);
		CHECK(modifier_b->runs > 0);
		CHECK(modifier_a->position_seen_in_update == Vector3(5, 0, 0));
		CHECK(modifier_b->position_seen_in_update == Vector3(7, 0, 0));
		CHECK(skeleton_a->get_bone_pose_position(0) == Vector3(1, 0, 0));
		CHECK(skeleton_b->get_bone_pose_position(0) == Vector3(2, 0, 0));
		CHECK(skeleton_a->get_bone_global_pose(0).origin == Vector3(1, 0, 0));
		CHECK(skeleton_b->get_bone_global_pose(0).origin == Vector3(2, 0, 0));
	}

	SUBCASE("An inactive modifier does not run and the pose is kept") {
		modifier_a->set_active(false);
		SceneTree::get_singleton()->process(0);
		CHECK(modifier_a->runs == 0);
		CHECK(modifier_b->runs > 0);
		CHECK(modifier_a->position_seen_in_update == Vector3(1, 0, 0));
		CHECK(skeleton_a->get_bone_pose_position(0) == Vector3(1, 0, 0));
		CHECK(skeleton_b->get_bone_pose_position(0) == Vector3(2, 0, 0));

		// A pose set while the modifier is inactive is kept as well.
		skeleton_a->set_bone_pose_position(0, Vector3(3, 0, 0));
		SceneTree::get_singleton()->process(0);
		CHECK(modifier_a->runs == 0);
		CHECK(modifier_a->position_seen_in_update == Vector3(3, 0, 0));
		CHECK(skeleton_a->get_bone_pose_position(0) == Vector3(3, 0, 0));

		// Once it is active again it runs, and the pose is restored after the update.
		modifier_a->set_active(true);
		skeleton_a->set_bone_pose_position(0, Vector3(4, 0, 0));
		SceneTree::get_singleton()->process(0);
		CHECK(modifier_a->runs > 0);
		CHECK(modifier_a->position_seen_in_update == Vector3(5, 0, 0));
		CHECK(skeleton_a->get_bone_pose_position(0) == Vector3(4, 0, 0));
		CHECK(skeleton_a->get_bone_global_pose(0).origin == Vector3(4, 0, 0));
	}

	memdelete(skeleton_a);
	memdelete(skeleton_b);
}

#if !defined(DISABLE_DEPRECATED) && !defined(PHYSICS_3D_DISABLED)
TEST_CASE("[SceneTree][Skeleton3D] Poses with the hidden physical bone simulator") {
	// A skeleton has a hidden simulator for compatibility, which is an active modifier by default.
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->add_bone("root");
	skeleton->set_bone_rest(0, Transform3D());
	PhysicalBone3D *physical_bone = memnew(PhysicalBone3D);
	physical_bone->set_bone_name("root");
	skeleton->add_child(physical_bone);
	SceneTree::get_singleton()->get_root()->add_child(skeleton);
	TestSkeletonObserver observer;
	observer.skeleton = skeleton;
	skeleton->connect(SceneStringName(skeleton_updated), callable_mp(&observer, &TestSkeletonObserver::skeleton_updated));

	skeleton->set_bone_pose_position(0, Vector3(1, 0, 0));
	SceneTree::get_singleton()->process(0);
	CHECK(observer.position_seen_in_update == Vector3(1, 0, 0));
	CHECK(skeleton->get_bone_pose_position(0) == Vector3(1, 0, 0));

	SUBCASE("A pose set in a handler of the signal is reverted after the update") {
		observer.set_position = true;
		skeleton->set_bone_pose_position(0, Vector3(2, 0, 0));
		SceneTree::get_singleton()->process(0);
		CHECK(observer.position_seen_in_update == Vector3(2, 0, 0));
		CHECK(observer.position_set_in_update == Vector3(9, 0, 0));
		CHECK(skeleton->get_bone_pose_position(0) == Vector3(2, 0, 0));
		CHECK(skeleton->get_bone_global_pose(0).origin == Vector3(2, 0, 0));
	}

	SUBCASE("The same without the hidden simulator being active") {
		skeleton->set_animate_physical_bones(false);
		observer.set_position = true;
		skeleton->set_bone_pose_position(0, Vector3(2, 0, 0));
		SceneTree::get_singleton()->process(0);
		CHECK(observer.position_seen_in_update == Vector3(2, 0, 0));
		CHECK(observer.position_set_in_update == Vector3(9, 0, 0));
		CHECK(skeleton->get_bone_pose_position(0) == Vector3(2, 0, 0));
		CHECK(skeleton->get_bone_global_pose(0).origin == Vector3(2, 0, 0));
	}

	SUBCASE("Poses are restored after the update while bones are simulated") {
		skeleton->physical_bones_start_simulation_on(TypedArray<StringName>());
		// The simulator holds the pose from the start of the simulation and applies it in the update.
		skeleton->set_bone_pose_position(0, Vector3(4, 0, 0));
		SceneTree::get_singleton()->process(0);
		CHECK(observer.position_seen_in_update == Vector3(1, 0, 0));
		CHECK(skeleton->get_bone_pose_position(0) == Vector3(4, 0, 0));

		skeleton->physical_bones_stop_simulation();
		skeleton->set_bone_pose_position(0, Vector3(6, 0, 0));
		SceneTree::get_singleton()->process(0);
		CHECK(observer.position_seen_in_update == Vector3(6, 0, 0));
		CHECK(skeleton->get_bone_pose_position(0) == Vector3(6, 0, 0));
		CHECK(skeleton->get_bone_global_pose(0).origin == Vector3(6, 0, 0));
	}

	memdelete(skeleton);
}
#endif // !defined(DISABLE_DEPRECATED) && !defined(PHYSICS_3D_DISABLED)

} // namespace TestSkeleton3D

#endif // _3D_DISABLED
