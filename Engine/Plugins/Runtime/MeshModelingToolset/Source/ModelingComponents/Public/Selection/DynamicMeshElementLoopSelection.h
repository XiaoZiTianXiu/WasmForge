// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#define UE_API MODELINGCOMPONENTS_API

namespace UE::Geometry
{
	class FDynamicMesh3;
	class FGroupTopology;
	struct FGeometrySelection;

	/**
	 * Add the loop from InAnchorElement to InClickedElement to InOutSelection, which must be a polygroup selection.
	 * Corners and group edges follow edge loops and groups follow face loops, by the element type of InOutSelection.
	 * The shortest run between the two elements is added, or the whole loop if they are neighbors on it.
	 * @param InTopology polygroup topology of InMesh that the selection IDs refer to
	 * @return false if InOutSelection is not a polygroup selection, the elements are the same, or no loop runs through both
	 */
	UE_EXPERIMENTAL(5.9, "Element loop selection is experimental while the API is under active development.")
	UE_API bool AddElementLoopToSelection(
		const FDynamicMesh3& InMesh,
		const FGroupTopology& InTopology,
		uint64 InAnchorElement,
		uint64 InClickedElement,
		FGeometrySelection& InOutSelection);
}

#undef UE_API
