// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Subsystem/MetaHumanCharacterMeshImportContext.h"

void FMetaHumanCharacterEditorMeshImportContext::MeshImportFinished()
{
	MeshImportTaskRunner.Reset();
	MeshImportStartTime = 0.0f;
	MeshImportProgressHandle.Reset();
	MeshImportNotificationItem.Reset();
}

bool FMetaHumanCharacterEditorMeshImportContext::HasActiveRequest() const
{
	return MeshImportTaskRunner.IsValid();
}
