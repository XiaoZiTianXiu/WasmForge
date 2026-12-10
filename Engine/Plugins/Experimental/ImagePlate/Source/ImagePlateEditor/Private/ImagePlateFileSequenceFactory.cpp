// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImagePlateFileSequenceFactory.h"
#include "ImagePlateFileSequence.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ImagePlateFileSequenceFactory)

#define LOCTEXT_NAMESPACE "ImagePlateFileSequenceFactory"

UImagePlateFileSequenceFactory::UImagePlateFileSequenceFactory(const FObjectInitializer& ObjectInitializer)
 : Super(ObjectInitializer)
{
	bCreateNew = true;
	SupportedClass = UImagePlateFileSequence::StaticClass();
}

FText UImagePlateFileSequenceFactory::GetDisplayName() const
{
	return LOCTEXT("ImagePlateFileSequenceFactoryDescription", "Image Plate File Sequence");
}

UObject* UImagePlateFileSequenceFactory::FactoryCreateNew(UClass* Class,UObject* InParent,FName Name,EObjectFlags Flags,UObject* Context,FFeedbackContext* Warn)
{
	return NewObject<UImagePlateFileSequence>(InParent, Name, Flags);
}

#undef LOCTEXT_NAMESPACE

