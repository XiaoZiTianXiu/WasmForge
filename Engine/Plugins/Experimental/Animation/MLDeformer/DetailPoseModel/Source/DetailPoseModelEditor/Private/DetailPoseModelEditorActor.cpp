// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DetailPoseModelEditorActor.h"
#include "DetailPoseModelInstance.h"
#include "MLDeformerComponent.h"
#include "GeometryCacheComponent.h"
#include "GeometryCache.h"

namespace UE::DetailPoseModel
{
	FDetailPoseModelEditorActor::FDetailPoseModelEditorActor(const FConstructSettings& Settings)
		: FMLDeformerGeomCacheActor(Settings)
	{
	}

	FDetailPoseModelEditorActor::~FDetailPoseModelEditorActor() = default;

	void FDetailPoseModelEditorActor::SetGeometryCache(UGeometryCache* InGeometryCache) const
	{
		if (GeomCacheComponent && GeomCacheComponent->GetGeometryCache() != InGeometryCache)
		{
			GeomCacheComponent->SetGeometryCache(InGeometryCache);
		}
	}

	void FDetailPoseModelEditorActor::SetTrackedComponent(const UMLDeformerComponent* InComponent)
	{
		TrackedComponent = InComponent;
	}

	void FDetailPoseModelEditorActor::Tick() const
	{
		const UMLDeformerComponent* Component = TrackedComponent.Get();
		if (!GeomCacheComponent || !Component)
		{
			return;
		}

		const UGeometryCache* GeomCache = GeomCacheComponent->GetGeometryCache();
		if (!GeomCache)
		{
			return;
		}
		const UDetailPoseModelInstance* ModelInstance = Cast<UDetailPoseModelInstance>(Component->GetModelInstance());
		if (ModelInstance)
		{
			const int32 FrameIndex = ModelInstance->GetBestDetailPoseIndex();
			if (FrameIndex >= 0 && int64(FrameIndex) < (int64(GeomCache->GetEndFrame()) - GeomCache->GetStartFrame() + 1))
			{
				GeomCacheComponent->SetManualTick(true);
				const float NewTimeValue = GeomCacheComponent->GetTimeAtFrame(FrameIndex + GeomCache->GetStartFrame());
				const float CurrentTime = GeomCacheComponent->GetAnimationTime();
				if (FMath::Abs(NewTimeValue - CurrentTime) > 0.00001f)
				{
					GeomCacheComponent->TickAtThisTime(NewTimeValue, false, false, false);
				}
			}
		}
	}
}	// namespace UE::DetailPoseModel
