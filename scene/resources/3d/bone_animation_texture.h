/**************************************************************************/
/*  bone_animation_texture.h                                              */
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

#include "scene/resources/image_texture.h"

class AnimationLibrary;
class Skeleton3D;
class Skin;

// Holds the bone matrices of skeleton animations, so that a material can play them in the vertex shader.
// The first row of pixels describes the animations: the first row of its frames, the number of frames
// (negative if the animation does not loop) and the frames per second. After that comes one row per frame,
// with the three rows of each bone's matrix next to each other.
class BoneAnimationTexture : public ImageTexture {
	GDCLASS(BoneAnimationTexture, ImageTexture);

	PackedStringArray animation_names;

protected:
	static void _bind_methods();

	void _set_animation_names(const PackedStringArray &p_names);

public:
	Error bake(RequiredParam<Skeleton3D> p_skeleton, RequiredParam<AnimationLibrary> p_library, const Ref<Skin> &p_skin, float p_fps);

	PackedStringArray get_animation_names() const;
	int find_animation(const String &p_name) const;
	Color get_instance_custom_data(const String &p_name, float p_time_offset, float p_speed, const String &p_blend_name, float p_blend_amount) const;
};
