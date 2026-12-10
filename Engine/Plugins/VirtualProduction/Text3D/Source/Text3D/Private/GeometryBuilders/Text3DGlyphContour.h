// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "GeometryBuilders/Text3DGlyphPart.h"

class FText3DGlyphContour final : public TArray<FText3DGlyphPartPtr>
{
public:
	struct FPathEntry
	{
		int32 Prev;
		int32 Next;
	};

	FText3DGlyphContour() = default;
	~FText3DGlyphContour();

	int32 Find(const FText3DGlyphPartConstPtr Edge)
	{
		return TArray<FText3DGlyphPartPtr>::Find(ConstCastSharedPtr<FText3DGlyphPart>(Edge));
	}

	/**
	 * Set Prev and Next in parts.
	 */
	void SetNeighbours();
	/**
	 * Copy parts from other contour.
	 * @param Other - Controur from which parts should be copied.
	 */
	void CopyFrom(const FText3DGlyphContour& Other);
};
