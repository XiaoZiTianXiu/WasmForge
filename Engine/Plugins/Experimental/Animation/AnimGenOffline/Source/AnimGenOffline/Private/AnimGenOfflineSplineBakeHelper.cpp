// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineSplineBakeHelper.h"

#include "AnimGenOfflineSplineActor.h"
#include "Misc/AssertionMacros.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UObjectHash.h"

namespace UE::AnimGenOffline
{
	void FAnimGenOfflineSplineBakeHelper::PostEvaluation(UMovieScene* MovieScene, FFrameNumber Frame)
	{
		if (!ensureMsgf(!bIsPlacingMounts, TEXT("Placing spline mounts started another bake evaluation.")))
		{
			return;
		}
		TGuardValue<bool> PlacingMountsGuard(bIsPlacingMounts, true);

		// Collected before any mount moves, since placing a mount can create objects, which is not allowed while the object hash is iterated.
		SplineActorObjects.Reset();
		GetObjectsOfClass(AAnimGenOfflineSplineActor::StaticClass(), SplineActorObjects, true, RF_ClassDefaultObject | RF_ArchetypeObject, EInternalObjectFlags::Garbage);
		for (UObject* Object : SplineActorObjects)
		{
			AAnimGenOfflineSplineActor* SplineActor = Cast<AAnimGenOfflineSplineActor>(Object);
			if (!IsValid(SplineActor) || !SplineActor->GetWorld())
			{
				continue;
			}
			// Placing a mount only applies the rail properties it already has, so spline actors of other sequences stay where they are.
			SplineActor->ApplyRailPosition();
		}
		SplineActorObjects.Reset();
	}
}
