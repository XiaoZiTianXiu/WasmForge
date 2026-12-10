// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/StrongSlateImageBrush.h"

FStrongSlateImageBrush::FStrongSlateImageBrush(UObject* InResourceObject, const UE::Slate::FDeprecateVector2DParameter& InImageSize, 
	const FSlateColor& InTint, ESlateBrushTileType::Type InTiling, ESlateBrushImageType::Type InImageType)
	: FSlateImageBrush(InResourceObject, InImageSize, InTint, InTiling, InImageType)
	, ResourceObjectPtr(InResourceObject)
{
}

FString FStrongSlateImageBrush::GetReferencerName() const
{
	static const FString ReferencerName = TEXT("StrongSlateImageBrush");
	return ReferencerName;
}

void FStrongSlateImageBrush::AddReferencedObjects(FReferenceCollector& InCollector)
{
	if (ResourceObjectPtr)
	{
		InCollector.AddReferencedObject(ResourceObjectPtr);
	}
}
