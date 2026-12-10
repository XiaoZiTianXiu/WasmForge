// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGSpatialToolset.h"

#include "PCGEditorSubsystem.h"
#include "PCGToolsetHelpers.h"

UPCGExecuteGraphInstanceAsyncResult* UPCGSpatialToolset::RunPCGInstantGraph(UPCGGraph* Graph, const TMap<FString, FString>& Params)
{
	if (UPCGEditorSubsystem* Subsystem = UE::PCGToolset::Private::GetPCGEditorSubsystem())
	{
		return Subsystem->ExecuteTransientGraphAsync(Graph, Params);
	}

	return {};
}
