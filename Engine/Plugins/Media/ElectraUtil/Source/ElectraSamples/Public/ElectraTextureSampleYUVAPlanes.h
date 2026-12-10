// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "Containers/Array.h"
#include "Math/IntPoint.h"
#include "Misc/Optional.h"
#include "Misc/TVariant.h"

struct FElectraTextureSampleYUVAPlaneDesc
{
	struct FPlane
	{
		/**
		 * If this plane has been allocated by itself this is the storage for it.
		 */
		TSharedPtr<TArray64<uint8>, ESPMode::ThreadSafe> Buffer;
		
		/**
		 * The address of the top-leftmost first pixel in either the dedicated plane
		 * storage or a buffer shared by all planes. 
		 * Only set if the plane is actively used.
		 */
		void* Address {nullptr};
		
		/**
		 * The active pixel area, not including any horizontal padding on the right.
		 * There is no vertical padding.
		 */
		FIntPoint Dimension {0,0};
		
		/**
		 * The number of bytes for a single row including any padding on the right.
		 */
		uint32 BytesPerRow {0};
		
		/**
		 * Value scale factor. If a pixel is stored in 16 bits its actual value may be
		 * stored in the lower 10 or 12 bits only, in which case a scale factor the
		 * value needs to be multiplied by to bring it into the full 16 bit range is
		 * stored here.
		 */
		float ScaleFactor {1.0f};
		
		/**
		 * The number of bytes used to store a single pixel value.
		 */
		uint8 BytesPerPixel {0};
		
		/**
		 * The number of bits that represent the pixel value.
		 */
		uint8 BitDepth {0};
	};
	enum EPlaneIndex
	{
		Y = 0,
		U = 1,
		V = 2,
		A = 3
	};
	/**
	 * The individual Y,U,V and A planes.
	 */
	FPlane Planes[4];
	
	/**
	 * If all plane data is stored in a single buffer it is managed here with the
	 * individual planes not using their `Buffer` but only the `Address` member.
	 */
	TSharedPtr<TArray64<uint8>, ESPMode::ThreadSafe> Buffer;
};
