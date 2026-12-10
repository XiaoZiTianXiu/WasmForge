// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "HeadlessChaosTestUtility.h"

namespace ChaosTest {

	void SphereRaycast();

	void PlaneRaycast();

	void CylinderRaycast();

	void TaperedCylinderRaycast();

	void CapsuleRaycast();

	void CapsuleRaycastFastLargeDistance();

	void CapsuleRaycastMissWithEndPointOnBounds();

	void TriangleRaycast();

	void TriangleRaycastDenegerated();

	void BoxRaycast();

	void VectorizedAABBRaycast();

	void ScaledRaycast();

	void TransformedRaycast();

	void UnionRaycast();

	void IntersectionRaycast();
}