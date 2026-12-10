// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineGeneratorComponentTypes.h"
#include "EntitySystem/MovieSceneComponentRegistry.h"
#include "EntitySystem/MovieSceneEntityFactoryTemplates.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"

namespace UE::AnimGenOffline
{
	static TUniquePtr<FAnimGenOfflineGeneratorComponentTypes> GAnimGenOfflineGeneratorComponentTypes;
	static bool GAnimGenOfflineGeneratorComponentTypesDestroyed = false;

	FAnimGenOfflineGeneratorComponentTypes::FAnimGenOfflineGeneratorComponentTypes()
	{
		using namespace UE::MovieScene;
		FComponentRegistry* ComponentRegistry = UMovieSceneEntitySystemLinker::GetComponents();
		ComponentRegistry->NewComponentType(&Generator, TEXT("AnimGenOfflineGenerator"));
		ComponentRegistry->Factories.DuplicateChildComponent(Generator);
	}

	FAnimGenOfflineGeneratorComponentTypes* FAnimGenOfflineGeneratorComponentTypes::Get()
	{
		if (!GAnimGenOfflineGeneratorComponentTypes.IsValid())
		{
			check(!GAnimGenOfflineGeneratorComponentTypesDestroyed);
			GAnimGenOfflineGeneratorComponentTypes.Reset(new FAnimGenOfflineGeneratorComponentTypes());
		}
		return GAnimGenOfflineGeneratorComponentTypes.Get();
	}

	void FAnimGenOfflineGeneratorComponentTypes::Destroy()
	{
		GAnimGenOfflineGeneratorComponentTypes.Reset();
		GAnimGenOfflineGeneratorComponentTypesDestroyed = true;
	}
} // namespace UE::AnimGenOffline
