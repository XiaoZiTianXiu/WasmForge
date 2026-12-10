// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MLDeformerGeomCacheActor.h"

class UGeometryCache;
class UMLDeformerComponent;

namespace UE::NearestNeighborModel
{
	enum : int32
	{
		ActorID_NearestNeighborActors = 6
	};

	class FNearestNeighborEditorModelActor
		: public UE::MLDeformer::FMLDeformerGeomCacheActor
	{
	public:
		FNearestNeighborEditorModelActor(const FConstructSettings& Settings);
		virtual ~FNearestNeighborEditorModelActor();

		void SetGeometryCache(UGeometryCache* InGeometryCache) const;
		void SetTrackedComponent(const UMLDeformerComponent* InComponent, int32 InSectionIndex);
		void Tick() const;
	
	private:
		int32 SectionIndex = INDEX_NONE;
		TWeakObjectPtr<const UMLDeformerComponent> TrackedComponent;
	};
}	// namespace UE::NearestNeighborModel
