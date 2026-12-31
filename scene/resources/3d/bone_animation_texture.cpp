/**************************************************************************/
/*  bone_animation_texture.cpp                                            */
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

#include "bone_animation_texture.h"

#include "core/object/class_db.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/resources/3d/skin.h"
#include "scene/resources/animation_library.h"

Error BoneAnimationTexture::bake(RequiredParam<Skeleton3D> rp_skeleton, RequiredParam<AnimationLibrary> rp_library, const Ref<Skin> &p_skin, float p_fps) {
	EXTRACT_PARAM_OR_FAIL_V(p_skeleton, rp_skeleton, ERR_INVALID_PARAMETER);
	EXTRACT_PARAM_OR_FAIL_V(p_library, rp_library, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(p_fps <= 0.0f, ERR_INVALID_PARAMETER, "The number of frames per second must be above 0.");

	Ref<Skin> skin = p_skin;
	if (skin.is_null()) {
		skin = p_skeleton->create_skin_from_rest_transforms();
	}
	const int bind_count = skin->get_bind_count();
	ERR_FAIL_COND_V_MSG(bind_count == 0, ERR_INVALID_PARAMETER, "The skin has no bones.");

	LocalVector<int> bind_bones;
	for (int i = 0; i < bind_count; i++) {
		const StringName bind_name = skin->get_bind_name(i);
		const int bone = bind_name != StringName() ? p_skeleton->find_bone(bind_name) : skin->get_bind_bone(i);
		ERR_FAIL_INDEX_V_MSG(bone, p_skeleton->get_bone_count(), ERR_INVALID_PARAMETER, vformat("Bone %d of the skin is not in the skeleton.", i));
		bind_bones.push_back(bone);
	}

	// Sort the bones so that parents come before their children.
	LocalVector<int> bone_order;
	for (int bone : p_skeleton->get_parentless_bones()) {
		bone_order.push_back(bone);
	}
	for (uint32_t i = 0; i < bone_order.size(); i++) {
		for (int bone : p_skeleton->get_bone_children(bone_order[i])) {
			bone_order.push_back(bone);
		}
	}

	LocalVector<StringName> names;
	p_library->get_animation_list(&names);
	names.erase(SNAME("RESET"));
	ERR_FAIL_COND_V_MSG(names.is_empty(), ERR_INVALID_PARAMETER, "The library has no animations.");

	struct Clip {
		int first_row = 0;
		int frame_count = 0;
		double fps = 0.0;
	};
	LocalVector<Clip> clips;
	int height = 1;
	for (const StringName &animation_name : names) {
		Ref<Animation> animation = p_library->get_animation(animation_name);
		const double length = MAX((double)animation->get_length(), 0.001);

		Clip clip;
		clip.first_row = height;
		if (animation->get_loop_mode() == Animation::LOOP_NONE) {
			const int steps = MAX(1, (int)Math::ceil(length * p_fps - CMP_EPSILON));
			clip.frame_count = steps + 1;
			clip.fps = steps / length;
		} else {
			// The last frame is followed by the first one, so the end of the animation needs no frame of its own.
			const double loop_length = animation->get_loop_mode() == Animation::LOOP_PINGPONG ? length * 2.0 : length;
			clip.frame_count = MAX(1, (int)Math::round(loop_length * p_fps));
			clip.fps = clip.frame_count / loop_length;
		}
		height += clip.frame_count;
		clips.push_back(clip);
	}
	ERR_FAIL_COND_V_MSG(height > 16384, ERR_INVALID_PARAMETER, vformat("The animations have %d frames in total, which is more than a texture can hold. Lower the frames per second or use fewer animations.", height));

	const int width = MAX(bind_count * 3, (int)names.size());
	Vector<uint8_t> data;
	data.resize_initialized(width * height * 4 * sizeof(float));
	float *texels = reinterpret_cast<float *>(data.ptrw());

	struct BoneTracks {
		int position = -1;
		int rotation = -1;
		int scale = -1;
	};
	LocalVector<BoneTracks> bone_tracks;
	LocalVector<Transform3D> global_poses;
	global_poses.resize(p_skeleton->get_bone_count());

	for (uint32_t i = 0; i < names.size(); i++) {
		Ref<Animation> animation = p_library->get_animation(names[i]);
		const bool looping = animation->get_loop_mode() != Animation::LOOP_NONE;
		const double length = animation->get_length();
		const Clip &clip = clips[i];

		texels[i * 4 + 0] = clip.first_row;
		texels[i * 4 + 1] = looping ? clip.frame_count : -clip.frame_count;
		texels[i * 4 + 2] = clip.fps;

		bone_tracks.clear();
		bone_tracks.resize_initialized(p_skeleton->get_bone_count());
		for (int j = 0; j < animation->get_track_count(); j++) {
			const NodePath path = animation->track_get_path(j);
			if (!animation->track_is_enabled(j) || animation->track_get_key_count(j) == 0 || path.get_subname_count() != 1) {
				continue;
			}
			const int bone = p_skeleton->find_bone(path.get_subname(0));
			if (bone < 0) {
				continue;
			}
			switch (animation->track_get_type(j)) {
				case Animation::TYPE_POSITION_3D: {
					bone_tracks[bone].position = j;
				} break;
				case Animation::TYPE_ROTATION_3D: {
					bone_tracks[bone].rotation = j;
				} break;
				case Animation::TYPE_SCALE_3D: {
					bone_tracks[bone].scale = j;
				} break;
				default:
					break;
			}
		}

		for (int j = 0; j < clip.frame_count; j++) {
			double time = j / clip.fps;
			if (time > length) {
				// The way back of an animation that goes back and forth.
				time = looping ? MAX(2.0 * length - time, 0.0) : length;
			}

			for (int bone : bone_order) {
				const Transform3D rest = p_skeleton->get_bone_rest(bone);
				Vector3 position = rest.origin;
				Quaternion rotation = rest.basis.get_rotation_quaternion();
				Vector3 scale = rest.basis.get_scale();

				const BoneTracks &tracks = bone_tracks[bone];
				if (tracks.position >= 0 && animation->try_position_track_interpolate(tracks.position, time, &position) == OK) {
					position *= p_skeleton->get_motion_scale();
				}
				if (tracks.rotation >= 0) {
					animation->try_rotation_track_interpolate(tracks.rotation, time, &rotation);
				}
				if (tracks.scale >= 0) {
					animation->try_scale_track_interpolate(tracks.scale, time, &scale);
				}

				const Transform3D pose(Basis(rotation, scale), position);
				const int parent = p_skeleton->get_bone_parent(bone);
				global_poses[bone] = parent >= 0 ? global_poses[parent] * pose : pose;
			}

			float *row = texels + (clip.first_row + j) * width * 4;
			for (int k = 0; k < bind_count; k++) {
				const Transform3D matrix = global_poses[bind_bones[k]] * skin->get_bind_pose(k);
				for (int l = 0; l < 3; l++) {
					*row++ = matrix.basis.rows[l].x;
					*row++ = matrix.basis.rows[l].y;
					*row++ = matrix.basis.rows[l].z;
					*row++ = matrix.origin[l];
				}
			}
		}
	}

	animation_names.clear();
	for (const StringName &animation_name : names) {
		animation_names.push_back(animation_name);
	}
	set_image(Image::create_from_data(width, height, false, Image::FORMAT_RGBAF, data));

	return OK;
}

void BoneAnimationTexture::_set_animation_names(const PackedStringArray &p_names) {
	animation_names = p_names;
}

PackedStringArray BoneAnimationTexture::get_animation_names() const {
	return animation_names;
}

int BoneAnimationTexture::find_animation(const String &p_name) const {
	return animation_names.find(p_name);
}

Color BoneAnimationTexture::get_instance_custom_data(const String &p_name, float p_time_offset, float p_speed, const String &p_blend_name, float p_blend_amount) const {
	const int animation = find_animation(p_name);
	ERR_FAIL_COND_V_MSG(animation < 0, Color(0, 0, 0, 0), vformat("Animation not found: \"%s\".", p_name));

	Color custom_data(animation, p_time_offset, p_speed, 0.0);
	if (!p_blend_name.is_empty() && p_blend_amount > 0.0f) {
		const int blend_animation = find_animation(p_blend_name);
		ERR_FAIL_COND_V_MSG(blend_animation < 0, custom_data, vformat("Animation not found: \"%s\".", p_blend_name));
		if (p_blend_amount >= 1.0f) {
			custom_data.r = blend_animation;
		} else {
			// The fraction is the blend amount. Keep it below 1.0, also in the half precision that the Compatibility renderer stores.
			custom_data.a = blend_animation + MIN(p_blend_amount, 0.96875f);
		}
	}
	return custom_data;
}

void BoneAnimationTexture::_bind_methods() {
	ClassDB::bind_method(D_METHOD("bake", "skeleton", "library", "skin", "fps"), &BoneAnimationTexture::bake, DEFVAL(Ref<Skin>()), DEFVAL(30.0));
	ClassDB::bind_method(D_METHOD("get_animation_names"), &BoneAnimationTexture::get_animation_names);
	ClassDB::bind_method(D_METHOD("find_animation", "name"), &BoneAnimationTexture::find_animation);
	ClassDB::bind_method(D_METHOD("get_instance_custom_data", "name", "time_offset", "speed", "blend_name", "blend_amount"), &BoneAnimationTexture::get_instance_custom_data, DEFVAL(0.0), DEFVAL(1.0), DEFVAL(String()), DEFVAL(0.0));

	ClassDB::bind_method(D_METHOD("_set_animation_names", "names"), &BoneAnimationTexture::_set_animation_names);
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "_animation_names", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_INTERNAL), "_set_animation_names", "get_animation_names");
}
