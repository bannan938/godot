/**************************************************************************/
/*  test_animation_player.cpp                                             */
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

TEST_FORCE_LINK(test_animation_player)

#include "scene/animation/animation_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/animation.h"

#ifndef _3D_DISABLED
#include "scene/3d/skeleton_3d.h"
#endif // _3D_DISABLED

namespace TestAnimationPlayer {

TEST_CASE("[AnimationPlayer] get & set default_blend_time") {
	AnimationPlayer *animation_player = memnew(AnimationPlayer);
	animation_player->set_default_blend_time(4.0);

	CHECK(animation_player->get_default_blend_time() == doctest::Approx(4.0f));
	memdelete(animation_player);
}

TEST_CASE("[AnimationPlayer] get & set blend_time") {
	String anim1 = "animation1";
	String anim2 = "animation2";
	const Ref<Animation> animation1 = memnew(Animation);
	const Ref<Animation> animation2 = memnew(Animation);
	const Ref<AnimationLibrary> animation_library = memnew(AnimationLibrary);
	animation_library->add_animation(anim1, animation1);
	animation_library->add_animation(anim2, animation2);

	AnimationPlayer *animation_player = memnew(AnimationPlayer);
	animation_player->add_animation_library("", animation_library);

	animation_player->set_blend_time(anim1, anim2, 4.0);
	CHECK(animation_player->get_blend_time(anim1, anim2) == doctest::Approx(4.0f));
	memdelete(animation_player);
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][AnimationPlayer] A single animation gives a bone the rotation of its track") {
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->set_name("Skeleton3D");
	skeleton->add_bone("bone");
	skeleton->set_bone_rest(0, Transform3D(Basis(Quaternion::from_euler(Vector3(0.3, -0.8, 1.1)))));
	SceneTree::get_singleton()->get_root()->add_child(skeleton);

	const Ref<Animation> animation = memnew(Animation);
	animation->set_length(1.0);
	int track = animation->add_track(Animation::TYPE_ROTATION_3D);
	animation->track_set_path(track, NodePath(String(skeleton->get_name()) + ":bone"));
	animation->rotation_track_insert_key(track, 0.0, Quaternion::from_euler(Vector3(0.0, 1.0, 2.0)));
	// The second key is more than half a turn away from the rest.
	animation->rotation_track_insert_key(track, 1.0, Quaternion::from_euler(Vector3(-2.5, 2.0, -1.0)));
	const Ref<AnimationLibrary> animation_library = memnew(AnimationLibrary);
	animation_library->add_animation("turn", animation);

	AnimationPlayer *animation_player = memnew(AnimationPlayer);
	SceneTree::get_singleton()->get_root()->add_child(animation_player);
	animation_player->add_animation_library("", animation_library);
	animation_player->play("turn");

	double time = 0.0;
	const double steps[4] = { 0.0, 0.25, 0.5, 0.25 };
	for (int i = 0; i < 4; i++) {
		animation_player->advance(steps[i]);
		time += steps[i];
		Quaternion expected;
		CHECK(animation->try_rotation_track_interpolate(track, time, &expected) == OK);
		const Quaternion rotation = skeleton->get_bone_pose_rotation(0);
		CHECK(rotation.is_normalized());
		CHECK(Basis(rotation).is_equal_approx(Basis(expected)));
	}

	memdelete(animation_player);
	memdelete(skeleton);
}
#endif // _3D_DISABLED

} // namespace TestAnimationPlayer
