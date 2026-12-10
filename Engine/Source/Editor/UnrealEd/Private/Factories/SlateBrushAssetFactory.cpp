// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/SlateBrushAssetFactory.h"
#include "Styling/SlateBrush.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Engine/Texture2D.h"
#include "Slate/SlateBrushAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SlateBrushAssetFactory)

#define LOCTEXT_NAMESPACE "SlateBrushAssetFactory"

USlateBrushAssetFactory::USlateBrushAssetFactory( const FObjectInitializer& ObjectInitializer )
 : Super(ObjectInitializer)
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = USlateBrushAsset::StaticClass();
}


FText USlateBrushAssetFactory::GetDisplayName() const
{
	return LOCTEXT("SlateBrushAssetFactoryDescription", "Slate Brush");
}


bool USlateBrushAssetFactory::ConfigureProperties()
{
	return true;
}


UObject* USlateBrushAssetFactory::FactoryCreateNew(UClass* Class,UObject* InParent,FName Name,EObjectFlags Flags,UObject* Context,FFeedbackContext* Warn)
{
	USlateBrushAsset* NewSlateBrushAsset = NewObject<USlateBrushAsset>(InParent, Name, Flags);
	NewSlateBrushAsset->Brush = InitialTexture != NULL ? FSlateDynamicImageBrush( InitialTexture, FVector2D( InitialTexture->GetImportedSize() ), NAME_None ) : FSlateBrush();
	return NewSlateBrushAsset;
}

#undef LOCTEXT_NAMESPACE
