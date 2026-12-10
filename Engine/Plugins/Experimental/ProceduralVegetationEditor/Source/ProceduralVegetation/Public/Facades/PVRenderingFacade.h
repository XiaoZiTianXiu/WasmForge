// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "GeometryCollection/Facades/CollectionRenderingFacade.h"
#include "PVFoliageFacade.h"

namespace PV::Facades
{
	/**
	 * FPVRenderingFacade is used to build a collection that contains the render data required to render Procedural Vegetation
	 * Add functions to access and modify render data for Procedural Vegetation
	 */
	class PROCEDURALVEGETATION_API FPVRenderingFacade : public GeometryCollection::Facades::FRenderingFacade
	{
	public:
		FPVRenderingFacade(FManagedArrayCollection& InSelf);
		FPVRenderingFacade(const FManagedArrayCollection& InSelf);

		void DefineSchema();

		const FFoliageFacade& GetFoliageFacade() const;

		void CopyFrom(const FManagedArrayCollection& Other);

	protected:
		const FManagedArrayCollection& ConstProceduralVegetationCollection;
		FManagedArrayCollection* ProceduralVegetationCollection = nullptr;

		FFoliageFacade FoliageFacade;
	};
}
