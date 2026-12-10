// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Facades/PVRenderingFacade.h"

namespace PV::Facades
{
	FPVRenderingFacade::FPVRenderingFacade(FManagedArrayCollection& InSelf)
		: FRenderingFacade(InSelf)
		,ConstProceduralVegetationCollection(InSelf)
		,ProceduralVegetationCollection(&InSelf)
		,FoliageFacade(InSelf)
	{}

	FPVRenderingFacade::FPVRenderingFacade(const FManagedArrayCollection& InSelf)
		: FRenderingFacade(InSelf)
		,ConstProceduralVegetationCollection(InSelf)
		,ProceduralVegetationCollection(nullptr)
		,FoliageFacade(InSelf)
	{}

	void FPVRenderingFacade::DefineSchema()
	{
		FRenderingFacade::DefineSchema();
	}

	const FFoliageFacade& FPVRenderingFacade::GetFoliageFacade() const
	{
		return FoliageFacade;
	}

	void FPVRenderingFacade::CopyFrom(const FManagedArrayCollection& Other)
	{
		Other.CopyTo(ProceduralVegetationCollection);
	}
}

