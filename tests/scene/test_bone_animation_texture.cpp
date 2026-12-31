/**************************************************************************/
/*  test_bone_animation_texture.cpp                                       */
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

TEST_FORCE_LINK(test_bone_animation_texture)

#ifndef _3D_DISABLED

#include "scene/3d/skeleton_3d.h"
#include "scene/resources/3d/bone_animation_texture.h"
#include "scene/resources/3d/skin.h"
#include "scene/resources/animation_library.h"

namespace TestBoneAnimationTexture {

// Reads the matrix of a bone in one frame of an animation, the same way as the shader does.
static Transform3D get_matrix(const Ref<Image> &p_image, int p_animation, int p_frame, int p_bone) {
	const int row = (int)p_image->get_pixel(p_animation, 0).r + p_frame;
	Transform3D matrix;
	for (int i = 0; i < 3; i++) {
		const Color texel = p_image->get_pixel(p_bone * 3 + i, row);
		matrix.basis.rows[i] = Vector3(texel.r, texel.g, texel.b);
		matrix.origin[i] = texel.a;
	}
	return matrix;
}

TEST_CASE("[SceneTree][BoneAnimationTexture] Bake and read back") {
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->add_bone("root");
	skeleton->add_bone("tip");
	skeleton->set_bone_parent(1, 0);
	skeleton->set_bone_rest(0, Transform3D(Basis(), Vector3(0, 1, 0)));
	skeleton->set_bone_rest(1, Transform3D(Basis(), Vector3(0, 2, 0)));

	// Turns the root bone by 90 degrees in one second.
	Ref<Animation> turn;
	turn.instantiate();
	turn->set_length(1.0);
	int track = turn->add_track(Animation::TYPE_ROTATION_3D);
	turn->track_set_path(track, NodePath("Armature/Skeleton3D:root"));
	turn->rotation_track_insert_key(track, 0.0, Quaternion());
	turn->rotation_track_insert_key(track, 1.0, Quaternion(Vector3(0, 0, 1), Math::PI / 2.0));

	// Moves the tip bone up, over and over.
	Ref<Animation> move;
	move.instantiate();
	move->set_length(1.0);
	move->set_loop_mode(Animation::LOOP_LINEAR);
	track = move->add_track(Animation::TYPE_POSITION_3D);
	move->track_set_path(track, NodePath("Armature/Skeleton3D:tip"));
	move->position_track_insert_key(track, 0.0, Vector3(0, 2, 0));
	move->position_track_insert_key(track, 0.5, Vector3(0, 3, 0));
	move->position_track_insert_key(track, 1.0, Vector3(0, 2, 0));

	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("turn", turn);
	library->add_animation("move", move);
	library->add_animation("RESET", memnew(Animation));

	Ref<BoneAnimationTexture> texture;
	texture.instantiate();
	REQUIRE(texture->bake(skeleton, library, Ref<Skin>(), 10.0) == OK);

	// The names are sorted. RESET is not an animation to play.
	CHECK(texture->get_animation_names().size() == 2);
	CHECK(texture->find_animation("move") == 0);
	CHECK(texture->find_animation("turn") == 1);
	CHECK(texture->find_animation("jump") == -1);

	Ref<Image> image = texture->get_image();
	// The dummy renderer does not always keep the image.
	if (image.is_valid() && !image->is_empty()) {
		// One row for the description, 10 frames of the loop, and 11 for the other animation, which has to reach its end.
		CHECK(image->get_width() == 6);
		CHECK(image->get_height() == 1 + 10 + 11);
		CHECK(image->get_pixel(0, 0).is_equal_approx(Color(1, 10, 10, 0)));
		CHECK(image->get_pixel(1, 0).is_equal_approx(Color(11, -11, 10, 0)));

		// In the rest pose, vertices stay where they are.
		CHECK(get_matrix(image, 0, 0, 0).is_equal_approx(Transform3D()));
		CHECK(get_matrix(image, 0, 0, 1).is_equal_approx(Transform3D()));
		CHECK(get_matrix(image, 0, 5, 0).is_equal_approx(Transform3D()));
		CHECK(get_matrix(image, 0, 5, 1).is_equal_approx(Transform3D(Basis(), Vector3(0, 1, 0))));

		// The tip follows the root. A point at the tip (0, 3, 0) turns around the root at (0, 1, 0).
		CHECK(get_matrix(image, 1, 10, 0).xform(Vector3(0, 3, 0)).is_equal_approx(Vector3(-2, 1, 0)));
		CHECK(get_matrix(image, 1, 10, 1).xform(Vector3(0, 3, 0)).is_equal_approx(Vector3(-2, 1, 0)));
	}

	// The skeleton itself is not changed.
	CHECK(skeleton->get_bone_pose_position(1).is_equal_approx(Vector3()));

	memdelete(skeleton);
}

TEST_CASE("[SceneTree][BoneAnimationTexture] Instance custom data") {
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->add_bone("root");
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("idle", memnew(Animation));
	library->add_animation("run", memnew(Animation));

	Ref<BoneAnimationTexture> texture;
	texture.instantiate();
	REQUIRE(texture->bake(skeleton, library, Ref<Skin>(), 30.0) == OK);

	CHECK(texture->get_instance_custom_data("run", 0.5, 2.0, "", 0.0).is_equal_approx(Color(1, 0.5, 2, 0)));
	CHECK(texture->get_instance_custom_data("idle", 0.0, 1.0, "run", 0.25).is_equal_approx(Color(0, 0, 1, 1.25)));
	// A complete blend is the second animation alone.
	CHECK(texture->get_instance_custom_data("idle", 0.0, 1.0, "run", 1.0).is_equal_approx(Color(1, 0, 1, 0)));

	ERR_PRINT_OFF;
	CHECK(texture->get_instance_custom_data("jump", 0.0, 1.0, "", 0.0).is_equal_approx(Color(0, 0, 0, 0)));
	ERR_PRINT_ON;

	memdelete(skeleton);
}

} // namespace TestBoneAnimationTexture

#endif // _3D_DISABLED
