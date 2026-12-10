// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GDTF/Geometries/DMXGDTFGeometry.h"

namespace UE::DMX::GDTF
{
	/** This type of geometry is used to describe the layer of a media device that is used for representation of media files (XML node <MediaServerLayer>). */
	class DMXGDTF_API FDMXGDTFMediaServerCameraGeometry
		: public FDMXGDTFGeometry
	{
	public:
		FDMXGDTFMediaServerCameraGeometry(const TSharedRef<FDMXGDTFGeometryCollectBase>& InGeometryCollect)
			: FDMXGDTFGeometry(InGeometryCollect)
		{};
	};
}
