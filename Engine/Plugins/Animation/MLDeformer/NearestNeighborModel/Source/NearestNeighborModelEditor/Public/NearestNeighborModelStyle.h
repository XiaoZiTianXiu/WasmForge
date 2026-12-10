// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

#define UE_API NEARESTNEIGHBORMODELEDITOR_API

namespace UE::NearestNeighborModel
{
	class FNearestNeighborModelEditorStyle
		: public FSlateStyleSet
	{
	public:
		UE_API FNearestNeighborModelEditorStyle();
		UE_API virtual ~FNearestNeighborModelEditorStyle();

		static UE_API FNearestNeighborModelEditorStyle& Get();
	};

}	// namespace UE::NearestNeighborModel

#undef UE_API
