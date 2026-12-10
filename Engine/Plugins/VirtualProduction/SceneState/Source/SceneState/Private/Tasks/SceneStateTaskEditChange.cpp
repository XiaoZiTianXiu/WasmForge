// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tasks/SceneStateTaskEditChange.h"

namespace UE::SceneState
{

#if WITH_EDITOR
FTaskEditChange::FTaskEditChange()
	: FPropertyChangedEvent(nullptr)
{
}

bool FTaskEditChange::IsTaskChange() const
{
	return ChangedObject == ETaskObjectType::Task;
}

bool FTaskEditChange::IsTaskInstanceChange() const
{
	return ChangedObject == ETaskObjectType::TaskInstance;
}
#endif // WITH_EDITOR

} // UE::SceneState
