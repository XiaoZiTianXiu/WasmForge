// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Schema/PCGGraphParametersSchema.h"

#include "PCGGraph.h"
#include "HierarchyEditor/PropertyBagHierarchyViewModel.h"
#include "StructUtilsMetadata.h"

bool UPCGGraphParametersSchema::SupportsPinTypeContainer(TWeakPtr<const FEdGraphSchemaAction> SchemaAction, const FEdGraphPinType& PinType, const EPinContainerType& ContainerType) const
{
	return ContainerType == EPinContainerType::None || ContainerType == EPinContainerType::Array || ContainerType == EPinContainerType::Set;
}

UPropertyBagHierarchyRoot* UPCGGraphParametersSchema::GetHierarchyRoot(const TArray<UObject*>& ObjectsWithProperty) const
{
	if (ObjectsWithProperty.Num() != 1)
	{
		return nullptr;
	}
	
	if (UPCGGraphInterface* PCGGraphInterface = Cast<UPCGGraphInterface>(ObjectsWithProperty[0]))
	{
		return Cast<UPropertyBagHierarchyRoot>(PCGGraphInterface->GetUserParameterHierarchyRoot());
	}
	
	return nullptr;
}

TArray<UScriptStruct*> UPCGGraphParametersSchema::GetHierarchyPropertyMetaDataTypes(const FPropertyBagPropertyDesc& Desc) const
{
	return Super::GetHierarchyPropertyMetaDataTypes(Desc);
}

TSubclassOf<UPropertyBagHierarchyCategory> UPCGGraphParametersSchema::GetHierarchyCategoryType() const
{
	return UPCGPropertyBagHierarchyCategory::StaticClass();
}

TSubclassOf<UPropertyBagHierarchySection> UPCGGraphParametersSchema::GetHierarchySectionType() const
{
	return UPCGPropertyBagHierarchySection::StaticClass();
}
