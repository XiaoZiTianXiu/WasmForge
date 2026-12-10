// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/PCGGetLandscapeGrassTypes.h"

#include "PCGContext.h"
#include "PCGCommon.h"
#include "PCGParamData.h"
#include "PCGPin.h"
#include "Data/PCGLandscapeData.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttribute.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Utils/PCGLogErrors.h"

#include "LandscapeComponent.h"
#include "LandscapeGrassType.h"
#include "LandscapeProxy.h"
#include "LandscapeUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGGetLandscapeGrassTypes)

#define LOCTEXT_NAMESPACE "PCGGetLandscapeGrassTypesElement"

namespace PCGGetLandscapeGrassTypes
{
	const FName InputPinLabel = TEXT("Landscape");
}

#if WITH_EDITOR
FText UPCGGetLandscapeGrassTypesSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "Get Landscape Grass Types");
}

FText UPCGGetLandscapeGrassTypesSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip", "Emits an attribute set with the landscape grass types declared by the input landscape's components.");
}
#endif // WITH_EDITOR

TArray<FPCGPinProperties> UPCGGetLandscapeGrassTypesSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	FPCGPinProperties& InputPin = PinProperties.Emplace_GetRef(PCGGetLandscapeGrassTypes::InputPinLabel, EPCGDataType::Landscape);
	InputPin.SetRequiredPin();

	return PinProperties;
}

TArray<FPCGPinProperties> UPCGGetLandscapeGrassTypesSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	FPCGPinProperties& Pin = PinProperties.Emplace_GetRef(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Param);
	Pin.bAllowMultipleData = false;
	
	return PinProperties;
}

FPCGElementPtr UPCGGetLandscapeGrassTypesSettings::CreateElement() const
{
	return MakeShared<FPCGGetLandscapeGrassTypesElement>();
}

bool FPCGGetLandscapeGrassTypesElement::ExecuteInternal(FPCGContext* InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGGetLandscapeGrassTypesElement::ExecuteInternal);
	check(InContext);
	const UPCGGetLandscapeGrassTypesSettings* Settings = InContext->GetInputSettings<UPCGGetLandscapeGrassTypesSettings>();
	check(Settings);

	// Gather the unique named grass types across all input landscapes, in encounter order (first landscape, then AddUnique from each subsequent one) for a predictable output.
	TArray<TPair<FName, TObjectPtr<ULandscapeGrassType>>> NamedGrassTypes;
	TSet<FName> SeenGrassNames;

	// Adds each unique LGT declared by this component, in the order encountered, skipping any already seen on a previous component.
	auto GatherFromComponent = [&NamedGrassTypes, &SeenGrassNames](ULandscapeComponent* LandscapeComponent)
	{
		if (!LandscapeComponent)
		{
			return;
		}

		LandscapeComponent->UpdateGrassTypes();

		const TMap<FName, TObjectPtr<ULandscapeGrassType>> ValidNamedGrassTypes = UE::Landscape::Grass::FilterValidNamedGrassTypes(LandscapeComponent->GetNamedGrassTypes());

		for (const TPair<FName, TObjectPtr<ULandscapeGrassType>>& Pair : ValidNamedGrassTypes)
		{
			check(!Pair.Key.IsNone());
			bool bAlreadySeen = false;
			SeenGrassNames.Add(Pair.Key, &bAlreadySeen);

			if (!bAlreadySeen)
			{
				NamedGrassTypes.Emplace(Pair.Key, Pair.Value);
			}
		}
	};

	// Iterate every landscape data on the input pin, in input order.
	for (const FPCGTaggedData& Data : InContext->InputData.GetInputsByPin(PCGGetLandscapeGrassTypes::InputPinLabel))
	{
		if (const UPCGLandscapeData* LandscapeData = Cast<UPCGLandscapeData>(Data.Data))
		{
			for (const TSoftObjectPtr<ALandscapeProxy>& LandscapeProxyPtr : LandscapeData->Landscapes)
			{
				ALandscapeProxy* LandscapeProxy = LandscapeProxyPtr.Get();
				if (!LandscapeProxy)
				{
					continue;
				}

				for (ULandscapeComponent* LandscapeComponent : LandscapeProxy->LandscapeComponents)
				{
					GatherFromComponent(LandscapeComponent);
				}
			}
		}
	}

	UPCGParamData* OutParamData = FPCGContext::NewObject_AnyThread<UPCGParamData>(InContext);
	check(OutParamData && OutParamData->Metadata);

	FPCGMetadataAttribute<FName>* GrassNameAttribute = OutParamData->Metadata->CreateAttribute<FName>(Settings->GetGrassNameAttributeName(), NAME_None, /*bAllowsInterpolation=*/false, /*bOverrideParent=*/false);
	if (!GrassNameAttribute)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("GrassNameAttributeCreateFailed", "Failed to create attribute '{0}' on output parameter data."), FText::FromName(Settings->GetGrassNameAttributeName())), InContext);
		return true;
	}

	FPCGMetadataAttribute<FSoftObjectPath>* GrassTypeAttribute = OutParamData->Metadata->CreateAttribute<FSoftObjectPath>(Settings->GetGrassTypeAttributeName(), FSoftObjectPath(), /*bAllowsInterpolation=*/false, /*bOverrideParent=*/false);
	if (!GrassTypeAttribute)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("GrassTypeAttributeCreateFailed", "Failed to create attribute '{0}' on output parameter data."), FText::FromName(Settings->GetGrassTypeAttributeName())), InContext);
		return true;
	}

	for (const TPair<FName, TObjectPtr<ULandscapeGrassType>>& Pair : NamedGrassTypes)
	{
		const PCGMetadataEntryKey EntryKey = OutParamData->Metadata->AddEntry();
		GrassNameAttribute->SetValue(EntryKey, Pair.Key);
		GrassTypeAttribute->SetValue(EntryKey, FSoftObjectPath(Pair.Value));
	}

	FPCGTaggedData& Output = InContext->OutputData.TaggedData.Emplace_GetRef();
	Output.Data = OutParamData;
	Output.Pin = PCGPinConstants::DefaultOutputLabel;

	return true;
}

#undef LOCTEXT_NAMESPACE
