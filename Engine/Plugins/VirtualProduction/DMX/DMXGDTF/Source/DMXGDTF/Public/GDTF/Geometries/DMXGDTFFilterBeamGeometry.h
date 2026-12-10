// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GDTF/Geometries/DMXGDTFGeometry.h"

namespace UE::DMX::GDTF
{
	/** This type of geometry defines device parts with a beam filter (XML node <FilterBeam>). */
	class DMXGDTF_API FDMXGDTFFilterBeamGeometry
		: public FDMXGDTFGeometry
	{
	public:
		FDMXGDTFFilterBeamGeometry(const TSharedRef<FDMXGDTFGeometryCollectBase>& InGeometryCollect)
			: FDMXGDTFGeometry(InGeometryCollect)
		{};

		//~ Begin FDMXGDTFNode interface
		virtual const TCHAR* GetXmlTag() const override { return TEXT("FilterBeam"); }
		//~ End FDMXGDTFNode interface
	};
}
