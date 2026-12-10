// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "PostProcess/LensDistortion.h"
#include "RenderGraphBlackboard.h"
#include "Templates/Function.h"

namespace UE::Composite::Private
{
	/** Share source-camera LUTs across color and depth passes without retaining RDG textures across graphs. */
	struct FDistortionLUTCache
	{
		FLensDistortionLUT GetOrCreate(uint32 CameraActorId, TFunctionRef<FLensDistortionLUT()> CreateLUT)
		{
			if (const FLensDistortionLUT* LUT = CameraLUTs.Find(CameraActorId))
			{
				return *LUT;
			}

			// Cache missing calibration too, so every pass does not repeat the same unsuccessful lookup.
			return CameraLUTs.Add(CameraActorId, CreateLUT());
		}

	private:
		TMap<uint32, FLensDistortionLUT> CameraLUTs;
	};
}

RDG_REGISTER_BLACKBOARD_STRUCT(UE::Composite::Private::FDistortionLUTCache);
