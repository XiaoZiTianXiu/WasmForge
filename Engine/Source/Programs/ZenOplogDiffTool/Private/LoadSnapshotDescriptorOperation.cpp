// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoadSnapshotDescriptorOperation.h"
#include "ZenOplogDiffLogging.h"

FLoadSnapshotDescriptor::FLoadSnapshotDescriptor(FStringView SnapshotJson)
	: SnapshotJsonPath(SnapshotJson)
{
}

IOplogDiffOperation::ERunningState FLoadSnapshotDescriptor::Run()
{
	UE_LOGF(LogZenOplogDiffTool, Verbose, "Parsing snapshot descriptors from %ls", *SnapshotJsonPath);
	LoadedSnapshots = UE::ParseSnapshotDescriptorFromJson(SnapshotJsonPath);
	return LoadedSnapshots.Num() > 0 ? ERunningState::Success : ERunningState::Error;
}
