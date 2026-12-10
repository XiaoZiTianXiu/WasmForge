// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

namespace UE::CADKernel
{
	class FSurface;

	namespace SurfaceUtilities
	{
		TArray<TArray<FVector3f>> CADKERNEL_API GetPoles(const UE::CADKernel::FSurface& Surface);
		bool CADKERNEL_API IsPlanar(const UE::CADKernel::FSurface& Surface);
	}
}