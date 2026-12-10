// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ApplySnapshotPropertiesScope.h"

#include "LevelSnapshotsModule.h"

UE::LevelSnapshots::Private::FApplySnapshotPropertiesScope::FApplySnapshotPropertiesScope(const FApplySnapshotPropertiesParams& InParams)
	:
	Params(InParams)
{
	FLevelSnapshotsModule::GetInternalModuleInstance().OnPreApplySnapshotProperties(InParams);
}

UE::LevelSnapshots::Private::FApplySnapshotPropertiesScope::~FApplySnapshotPropertiesScope()
{
	FLevelSnapshotsModule::GetInternalModuleInstance().OnPostApplySnapshotProperties(Params);
}
