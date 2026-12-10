// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PVPresetLoaderSettings.h"
#include "PCGContext.h"
#include "PVCommon.h"

#define LOCTEXT_NAMESPACE "PVPresetLoaderSettings"

UPVPresetLoaderSettings::UPVPresetLoaderSettings()
{
#if WITH_EDITOR
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		bExposeToLibrary = false;
	}
#endif
}

#if WITH_EDITOR
FText UPVPresetLoaderSettings::GetCategoryOverride() const
{
	return PV::Categories::Development;
}

FText UPVPresetLoaderSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "[DEPRECATED] Procedural Vegetation Preset Loader");
}

FText UPVPresetLoaderSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip", "DEPRECATED: This node no longer produces output. Use the Grower or Extract from Mesh/Image nodes to create new growth data.");
}
#endif

TArray<FPCGPinProperties> UPVPresetLoaderSettings::InputPinProperties() const
{
	return TArray<FPCGPinProperties>();
}

TArray<FPCGPinProperties> UPVPresetLoaderSettings::OutputPinProperties() const
{
	return TArray<FPCGPinProperties>();
}

FPCGElementPtr UPVPresetLoaderSettings::CreateElement() const
{
	return MakeShared<FPVPresetLoaderElement>();
}

bool FPVPresetLoaderElement::ExecuteInternal(FPCGContext* InContext) const
{
	PCGLog::LogErrorOnGraph(FText::FromString(TEXT("This node doesn't produce any output. Use the Grower or Extract from Mesh/Image nodes to create new growth data.")));
	
	return true;
}

#undef LOCTEXT_NAMESPACE
