// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataLinkGraphEditorMenuContext.h"
#include "DataLinkGraphAssetToolkit.h"
#include "Preview/DataLinkPreviewData.h"
#include "Preview/DataLinkPreviewTool.h"
#include "StructUtils/StructView.h"

FConstStructView UDataLinkGraphEditorMenuContext::FindPreviewOutputData() const
{
	TSharedPtr<FDataLinkGraphAssetToolkit> Toolkit = ToolkitWeak.Pin();
	if (!Toolkit.IsValid())
	{
		return FConstStructView();
	}

	const UDataLinkPreviewData* const PreviewData = Toolkit->GetPreviewTool().GetPreviewData();
	if (!PreviewData)
	{
		return FConstStructView();
	}

	return PreviewData->OutputData;
}

FString UDataLinkGraphEditorMenuContext::GetAssetPath() const
{
	TSharedPtr<FDataLinkGraphAssetToolkit> Toolkit = ToolkitWeak.Pin();
	if (!Toolkit.IsValid())
	{
		return FString();
	}

	const TArray<UObject*>* Objects = Toolkit->GetObjectsCurrentlyBeingEdited();
	if (!Objects || Objects->IsEmpty())
	{
		return FString();
	}

	UObject* const Object = (*Objects)[0];
	if (!Object)
	{
		return FString();
	}

	if (const UPackage* Package = Object->GetPackage())
	{
		return FPaths::GetPath(Package->GetPathName());
	}

	return FString();
}
