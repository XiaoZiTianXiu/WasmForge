// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GDTF/Geometries/DMXGDTFGeometry.h"

namespace UE::DMX::GDTF
{
	/** This type of geometry is used to describe a magnet, a point where other geometries should be attached (XML node <Magnet>). */
	class DMXGDTF_API FDMXGDTFMagnetGeometry
		: public FDMXGDTFGeometry
	{
	public:
		FDMXGDTFMagnetGeometry(const TSharedRef<FDMXGDTFGeometryCollectBase>& InGeometryCollect)
			: FDMXGDTFGeometry(InGeometryCollect)
		{};

		//~ Begin FDMXGDTFNode interface
		virtual const TCHAR* GetXmlTag() const override { return TEXT("Magnet"); }
		//~ End FDMXGDTFNode interface
	};
}