// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateBindingDelegates.h"

namespace UE::SceneState
{

#if WITH_EDITOR
	TMulticastDelegate<void(const FStructIdChange&)> OnStructIdChanged;
#endif

} // UE::SceneState
