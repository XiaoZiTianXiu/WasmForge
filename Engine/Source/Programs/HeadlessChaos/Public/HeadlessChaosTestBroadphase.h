// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "HeadlessChaosTestUtility.h"

namespace ChaosTest {

	void GridBPTest();

	void GridBPEarlyExitTest();

	void GridBPTest2();

	void AABBTreeTest();

	void AABBTreeTestDynamic();

	void AABBTreeDirtyTreeTest();

	void AABBTreeDirtyGridTest();

	void AABBTreeTimesliceTest();

	void AABBTreeProgressCopyTimesliceTest();

	void DoForSweepIntersectCellsImpTest();

	void AABBTreeDirtyGridFunctionsWithEdgeCase();

	void BroadphaseCollectionTest();

	void BoundingVolumeNoBoundsTest();

	void SpatialAccelerationDirtyAndGlobalQueryStrestTest();
}