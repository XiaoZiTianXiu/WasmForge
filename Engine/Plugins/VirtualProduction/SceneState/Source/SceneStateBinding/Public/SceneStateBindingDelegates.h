// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Misc/Guid.h"
#include "UObject/ObjectPtr.h"

#define UE_API SCENESTATEBINDING_API

class UObject;

namespace UE::SceneState
{

#if WITH_EDITOR
	struct FStructIdChange
	{
		/** Owner of the binding collection */
		TObjectPtr<UObject> BindingOwner;
		/** Map of the old struct id to the new id */
		TMap<FGuid, FGuid> OldToNewStructIdMap;
	};
	/** Delegate called when a struct id has changed */
	extern UE_API TMulticastDelegate<void(const FStructIdChange&)> OnStructIdChanged;
#endif

} // UE::SceneState

#undef UE_API
