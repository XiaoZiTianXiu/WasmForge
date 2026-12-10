// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearchTracksComponentTypes.h"
#include "EntitySystem/MovieSceneComponentRegistry.h"
#include "EntitySystem/MovieSceneEntityFactoryTemplates.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"

namespace UE::MovieScene
{
	static TUniquePtr<FPoseSearchTracksComponentTypes> GPoseSearchTracksComponentTypes;
	static bool GPoseSearchTracksComponentTypesDestroyed = false;

	FPoseSearchTracksComponentTypes* FPoseSearchTracksComponentTypes::Get()
	{
		if (!GPoseSearchTracksComponentTypes.IsValid())
		{
			check(!GPoseSearchTracksComponentTypesDestroyed);
			GPoseSearchTracksComponentTypes.Reset(new FPoseSearchTracksComponentTypes);
		}
		return GPoseSearchTracksComponentTypes.Get();
	}

	void FPoseSearchTracksComponentTypes::Destroy()
	{
		GPoseSearchTracksComponentTypes.Reset();
		GPoseSearchTracksComponentTypesDestroyed = true;
	}

	FPoseSearchTracksComponentTypes::FPoseSearchTracksComponentTypes()
	{
		FComponentRegistry* ComponentRegistry = UMovieSceneEntitySystemLinker::GetComponents();

		ComponentRegistry->NewComponentType(&StitchAnim, TEXT("Stitch Animation"));

		ComponentRegistry->Factories.DuplicateChildComponent(StitchAnim);

	}

}