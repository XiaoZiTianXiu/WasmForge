// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EntitySystem/MovieSceneInitialValueCache.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"

namespace UE
{
namespace MovieScene
{


TEntitySystemLinkerExtensionID<FInitialValueCache> FInitialValueCache::GetExtensionID()
{
	static TEntitySystemLinkerExtensionID<FInitialValueCache> ID = UMovieSceneEntitySystemLinker::RegisterExtension<FInitialValueCache>();
	return ID;
}

TSharedPtr<FInitialValueCache> FInitialValueCache::GetGlobalInitialValues()
{
	static TWeakPtr<FInitialValueCache> GSharedInitialValues = MakeShared<FInitialValueCache>();

	TSharedPtr<FInitialValueCache> Ptr = GSharedInitialValues.Pin();
	if (!Ptr)
	{
		Ptr = MakeShared<FInitialValueCache>();
		GSharedInitialValues = Ptr;
	}
	return Ptr;
}

} // namespace MovieScene
} // namespace UE

