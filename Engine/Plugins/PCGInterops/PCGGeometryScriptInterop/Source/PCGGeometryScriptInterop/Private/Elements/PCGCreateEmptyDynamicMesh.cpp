// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/PCGCreateEmptyDynamicMesh.h"

#include "PCGContext.h"
#include "Data/PCGDynamicMeshData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGCreateEmptyDynamicMesh)

#define LOCTEXT_NAMESPACE "PCGCreateEmptyDynamicMeshElement"

#if WITH_EDITOR
FName UPCGCreateEmptyDynamicMeshSettings::GetDefaultNodeName() const
{
	return FName(TEXT("CreateEmptyDynamicMesh"));
}

FText UPCGCreateEmptyDynamicMeshSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "Create Empty Dynamic Mesh");
}

FText UPCGCreateEmptyDynamicMeshSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip", "Create an empty dynamic mesh data.");
}
#endif // WITH_EDITOR

FPCGElementPtr UPCGCreateEmptyDynamicMeshSettings::CreateElement() const
{
	return MakeShared<FPCGCreateEmptyDynamicMeshElement>();
}

TArray<FPCGPinProperties> UPCGCreateEmptyDynamicMeshSettings::InputPinProperties() const
{
	return {};
}

TArray<FPCGPinProperties> UPCGCreateEmptyDynamicMeshSettings::OutputPinProperties() const
{ 
	TArray<FPCGPinProperties> Properties;
	Properties.Emplace(PCGPinConstants::DefaultOutputLabel, EPCGDataType::DynamicMesh, false, false);
	return Properties;
}

bool FPCGCreateEmptyDynamicMeshElement::ExecuteInternal(FPCGContext* InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGCreateEmptyDynamicMeshElement::Execute);

	check(InContext);

	const UPCGCreateEmptyDynamicMeshSettings* Settings = InContext->GetInputSettings<UPCGCreateEmptyDynamicMeshSettings>();
	check(Settings);
	
	InContext->OutputData.TaggedData.Emplace_GetRef().Data = FPCGContext::NewObject_AnyThread<UPCGDynamicMeshData>(InContext);

	return true;
}

#undef LOCTEXT_NAMESPACE
