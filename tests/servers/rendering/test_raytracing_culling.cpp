/**************************************************************************/
/*  test_raytracing_culling.cpp                                           */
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

TEST_FORCE_LINK(test_raytracing_culling)

#include "core/math/projection.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_scene_cull.h"

namespace TestRaytracingCulling {

// Rounding errors of positions at the far end of the test frustum.
static const real_t TOLERANCE = 0.01;

static Transform3D get_camera_transform() {
	return Transform3D(Basis::from_euler(Vector3(0.3, -0.8, 0.1)), Vector3(4.0, 2.0, -7.0));
}

static Projection get_camera_projection() {
	Projection projection;
	projection.set_perspective(60.0, 16.0 / 9.0, 0.5, 50.0);
	return projection;
}

// How far a point is outside the volume that the planes enclose. Negative if it is inside.
static real_t get_distance_outside(const Vector<Plane> &p_planes, const Vector3 &p_point) {
	real_t distance = -1e20;
	for (const Plane &plane : p_planes) {
		distance = MAX(distance, plane.distance_to(p_point));
	}
	return distance;
}

TEST_CASE("[Raytracing] Camera planes face outwards") {
	// The functions below rely on this.
	const Vector<Plane> planes = get_camera_projection().get_projection_planes(get_camera_transform());
	REQUIRE(planes.size() == 6);

	const Vector3 inside = get_camera_transform().xform(Vector3(0.0, 0.0, -10.0));
	CHECK(get_distance_outside(planes, inside) < 0.0);
	const Vector3 behind = get_camera_transform().xform(Vector3(0.0, 0.0, 10.0));
	CHECK(get_distance_outside(planes, behind) > 0.0);
}

TEST_CASE("[Raytracing] Frustum grows by the range on all sides") {
	const Vector<Plane> camera_planes = get_camera_projection().get_projection_planes(get_camera_transform());
	const real_t range = 3.0;
	const Vector<Plane> planes = RendererSceneCull::raytracing_get_frustum_planes(camera_planes, range);
	REQUIRE(planes.size() == camera_planes.size());

	for (int i = 0; i < planes.size(); i++) {
		CHECK(planes[i].normal.is_equal_approx(camera_planes[i].normal));

		// A point on the plane of the camera, moved straight out.
		const Vector3 on_plane = camera_planes[i].normal * camera_planes[i].d;
		CHECK(planes[i].distance_to(on_plane + camera_planes[i].normal * (range - TOLERANCE)) < 0.0);
		CHECK(planes[i].distance_to(on_plane + camera_planes[i].normal * (range + TOLERANCE)) > 0.0);
	}

	// What the camera sees stays inside.
	Vector3 endpoints[8];
	REQUIRE(get_camera_projection().get_endpoints(get_camera_transform(), endpoints));
	for (const Vector3 &endpoint : endpoints) {
		CHECK(get_distance_outside(planes, endpoint) < TOLERANCE);
	}
}

TEST_CASE("[Raytracing] Frustum with a range of 0 is the frustum of the camera") {
	const Vector<Plane> camera_planes = get_camera_projection().get_projection_planes(get_camera_transform());
	const Vector<Plane> planes = RendererSceneCull::raytracing_get_frustum_planes(camera_planes, 0.0);
	REQUIRE(planes.size() == camera_planes.size());
	for (int i = 0; i < planes.size(); i++) {
		CHECK(planes[i] == camera_planes[i]);
	}
}

TEST_CASE("[Raytracing] Swept frustum holds the frustum moved along each direction") {
	const Vector<Plane> camera_planes = get_camera_projection().get_projection_planes(get_camera_transform());
	Vector3 endpoints[8];
	REQUIRE(get_camera_projection().get_endpoints(get_camera_transform(), endpoints));

	Vector<Vector3> directions;
	directions.push_back(Vector3(0.0, 1.0, 0.0));
	directions.push_back(Vector3(1.0, 2.0, -0.5).normalized());
	directions.push_back(Vector3(-3.0, 0.2, 1.0).normalized());
	const real_t range = 20.0;
	const Vector<Plane> planes = RendererSceneCull::raytracing_get_swept_frustum_planes(camera_planes, directions, range);
	REQUIRE(planes.size() == camera_planes.size());

	for (const Vector3 &direction : directions) {
		for (const Vector3 &endpoint : endpoints) {
			for (int step = 0; step <= 4; step++) {
				const Vector3 point = endpoint + direction * (range * step / 4.0);
				CHECK_MESSAGE(get_distance_outside(planes, point) < TOLERANCE, "A corner of the camera frustum, moved along a direction by up to the range, must be inside.");
			}
		}
	}
}

TEST_CASE("[Raytracing] Swept frustum never moves a plane inwards") {
	const Vector<Plane> camera_planes = get_camera_projection().get_projection_planes(get_camera_transform());
	const real_t range = 20.0;

	for (int i = 0; i < camera_planes.size(); i++) {
		// Straight out of one plane: this plane moves by the whole range.
		Vector<Vector3> directions;
		directions.push_back(camera_planes[i].normal);
		Vector<Plane> planes = RendererSceneCull::raytracing_get_swept_frustum_planes(camera_planes, directions, range);
		REQUIRE(planes.size() == camera_planes.size());
		CHECK(planes[i].d == doctest::Approx(camera_planes[i].d + range));
		for (int j = 0; j < planes.size(); j++) {
			CHECK(planes[j].normal.is_equal_approx(camera_planes[j].normal));
			CHECK(planes[j].d >= camera_planes[j].d);
			CHECK(planes[j].d <= camera_planes[j].d + range + TOLERANCE);
		}

		// Straight into the frustum through one plane: this plane stays.
		directions.clear();
		directions.push_back(-camera_planes[i].normal);
		planes = RendererSceneCull::raytracing_get_swept_frustum_planes(camera_planes, directions, range);
		REQUIRE(planes.size() == camera_planes.size());
		CHECK(planes[i].d == camera_planes[i].d);
		for (int j = 0; j < planes.size(); j++) {
			CHECK(planes[j].d >= camera_planes[j].d);
		}
	}
}

TEST_CASE("[Raytracing] Swept frustum without directions or range is the frustum of the camera") {
	const Vector<Plane> camera_planes = get_camera_projection().get_projection_planes(get_camera_transform());

	Vector<Plane> planes = RendererSceneCull::raytracing_get_swept_frustum_planes(camera_planes, Vector<Vector3>(), 20.0);
	REQUIRE(planes.size() == camera_planes.size());
	for (int i = 0; i < planes.size(); i++) {
		CHECK(planes[i] == camera_planes[i]);
	}

	Vector<Vector3> directions;
	directions.push_back(Vector3(0.0, 1.0, 0.0));
	planes = RendererSceneCull::raytracing_get_swept_frustum_planes(camera_planes, directions, 0.0);
	REQUIRE(planes.size() == camera_planes.size());
	for (int i = 0; i < planes.size(); i++) {
		CHECK(planes[i] == camera_planes[i]);
	}
}

TEST_CASE("[Raytracing] Transform of a surface with compressed positions") {
	// Compressed positions go from 0 to 1 over the AABB of the surface.
	const Vector3 compressed[] = { Vector3(0.0, 0.0, 0.0), Vector3(1.0, 1.0, 1.0), Vector3(0.25, 1.0, 0.5), Vector3(1.0, 0.0, 0.125) };
	const AABB aabbs[] = {
		AABB(Vector3(-1.0, -2.0, -3.0), Vector3(2.0, 4.0, 6.0)),
		AABB(Vector3(5.0, 0.5, -0.25), Vector3(0.001, 30.0, 1.0)),
		// A flat surface.
		AABB(Vector3(-4.0, 1.0, -4.0), Vector3(8.0, 0.0, 8.0)),
	};
	const Transform3D instance_transforms[] = {
		Transform3D(),
		Transform3D(Basis::from_euler(Vector3(0.4, 1.3, -2.0)), Vector3(10.0, -20.0, 30.0)),
		// Scaled differently along each axis.
		Transform3D(Basis::from_euler(Vector3(-1.0, 0.2, 0.7)).scaled_local(Vector3(0.5, 3.0, 1.5)), Vector3(-3.0, 0.0, 8.0)),
		// Mirrored.
		Transform3D(Basis::from_euler(Vector3(0.1, 0.2, 0.3)).scaled_local(Vector3(-1.0, 2.0, 1.0)), Vector3(1.0, 2.0, 3.0)),
	};

	for (const AABB &aabb : aabbs) {
		for (const Transform3D &instance_transform : instance_transforms) {
			const Transform3D transform = RendererRD::MeshStorage::raytracing_get_compressed_surface_transform(instance_transform, aabb);
			for (const Vector3 &position : compressed) {
				// The same as the vertex shader does, see _unpack_vertex_attributes().
				const Vector3 expected = instance_transform.xform(position * aabb.size + aabb.position);
				const Vector3 result = transform.xform(position);
				CHECK(result.distance_to(expected) < 0.001);
			}
		}
	}
}

} // namespace TestRaytracingCulling
