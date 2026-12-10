// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "DoodleEditorShareTarget.h"
#include "DoodleEditorShareTargetHandle.h"
#include "Templates/SharedPointer.h"

#define UE_API DOODLEEDITOR_API

namespace UE::Doodle
{

/** Handles registration and bookkeeping of share targets. */
class FShareTargetRegistry
{
public:
	UE_API static FShareTargetRegistry& Get();
	UE_API static FShareTargetRegistry* TryGet();
	static void TearDown();

	/** Registers a share target and takes ownership of it. Returns the handle needed to unregister it. */
	template<typename T, typename... InArgTypes> requires std::is_base_of_v<IShareTarget, T>
	FShareTargetHandle RegisterShareTarget(InArgTypes&&... InArgs)
	{
		return this->RegisterShareTargetImpl(MakeShared<T>(Forward<InArgTypes>(InArgs)...));
	}

	UE_API void UnregisterShareTarget(FShareTargetHandle InHandle);

	/** Gets all the share targets registered so far */
	TConstArrayView<TSharedRef<IShareTarget>> GetShareTargets() const;

private:
	UE_API FShareTargetHandle RegisterShareTargetImpl(TSharedRef<IShareTarget> InShareTarget);

	/** All the registered share targets */
	TArray<TSharedRef<IShareTarget>> ShareTargets;

	/** Handles to the respective registered share target. */
	TArray<FShareTargetHandle> Handles;

	/** Increasing number for each new handle generated */
	uint32 NextId = 1;
};

} // UE::Doodle

#undef UE_API
