/**************************************************************************/
/*  test_base_material_3d.cpp                                             */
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

TEST_FORCE_LINK(test_base_material_3d)

#ifndef _3D_DISABLED

#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"

namespace TestBaseMaterial3D {

static uint32_t get_property_usage(const Ref<StandardMaterial3D> &p_material, const String &p_name) {
	List<PropertyInfo> properties;
	p_material->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == p_name) {
			return property.usage;
		}
	}
	return PROPERTY_USAGE_NONE;
}

TEST_CASE("[SceneTree][BaseMaterial3D] Sheen") {
	Ref<StandardMaterial3D> material;
	material.instantiate();

	CHECK_FALSE(material->get_feature(BaseMaterial3D::FEATURE_SHEEN));
	CHECK(material->get_sheen() == doctest::Approx(1.0));
	CHECK(material->get_sheen_roughness() == doctest::Approx(0.5));
	CHECK(material->get_sheen_color().is_equal_approx(Color(1, 1, 1)));

	Ref<ImageTexture> texture = ImageTexture::create_from_image(Image::create_empty(4, 4, false, Image::FORMAT_RG8));
	material->set("sheen_enabled", true);
	material->set("sheen", 0.25);
	material->set("sheen_roughness", 0.75);
	material->set("sheen_color", Color(0.5, 0.25, 0.125));
	material->set("sheen_texture", texture);

	CHECK(material->get_feature(BaseMaterial3D::FEATURE_SHEEN));
	CHECK(material->get_sheen() == doctest::Approx(0.25));
	CHECK(material->get_sheen_roughness() == doctest::Approx(0.75));
	CHECK(material->get_sheen_color().is_equal_approx(Color(0.5, 0.25, 0.125)));
	CHECK(material->get_texture(BaseMaterial3D::TEXTURE_SHEEN) == texture);

	SUBCASE("The properties are only shown for lit materials") {
		CHECK(get_property_usage(material, "sheen_roughness") != PROPERTY_USAGE_NONE);
		material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		CHECK(get_property_usage(material, "sheen_roughness") == PROPERTY_USAGE_NONE);
	}
}

TEST_CASE("[SceneTree][BaseMaterial3D] Hair specular mode") {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	CHECK(material->get_specular_mode() == BaseMaterial3D::SPECULAR_SCHLICK_GGX);

	material->set("specular_mode", BaseMaterial3D::SPECULAR_HAIR);
	CHECK(material->get_specular_mode() == BaseMaterial3D::SPECULAR_HAIR);
}

} // namespace TestBaseMaterial3D

#endif // _3D_DISABLED
