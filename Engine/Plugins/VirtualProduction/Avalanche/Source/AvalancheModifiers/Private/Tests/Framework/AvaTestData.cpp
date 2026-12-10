// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/Framework/AvaTestData.h"

FAvaTestData::FAvaTestData()
{
	ExpectedConversionModifiers =
	{
		"DynamicMeshConverter"
	};

	ExpectedGeometryModifiers =
	{
		"Bend",
		"Bevel",
		"Boolean",
		"Extrude",
		"Mirror",
		"Normal",
		"Pattern",
		"PlaneCut",
		"Subdivide",
		"Taper",
	};

	ExpectedLayoutModifiersDynamicMesh =
	{
		"AlignBetween",
		"AutoFollow",
		"AutoSize",
		"GlobalOpacity",
		"GridArrange",
		"Justify",
		"LookAt",
		"MaterialParameter",
		"RadialArrange",
		"TranslucentSortPriority",
		"Visibility"
	};

	ExpectedLayoutModifiersStaticMesh =
	{
		"AlignBetween",
		"AutoFollow",
		"GlobalOpacity",
		"GridArrange",
		"Justify",
		"LookAt",
		"MaterialParameter",
		"RadialArrange",
		"TranslucentSortPriority",
		"Visibility"
	};

	ExpectedRenderingModifiers =
	{
		"TranslucentSortPriority",
		"Visibility"
	};
}
