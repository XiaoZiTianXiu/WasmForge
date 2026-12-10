// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImgMediaSourceFactory.h"
#include "Misc/Paths.h"
#include "ImgMediaSource.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ImgMediaSourceFactory)


/* UExrFileMediaSourceFactory structors
 *****************************************************************************/

UImgMediaSourceFactory::UImgMediaSourceFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// note: conflicts with .exr image import by TextureFactory in the import dialog
	// if you filter for *.exr it chooses the first extension alphabetically
	Formats.Add(TEXT("exr;EXR ImgMedia Image Sequence"));

	SupportedClass = UImgMediaSource::StaticClass();
	bEditorImport = true;
	
	// Required to allow texture factory to take priority when importing new image files
	ImportPriority = DefaultImportPriority - 1;
}


/* UFactory overrides
 *****************************************************************************/

UObject* UImgMediaSourceFactory::FactoryCreateFile(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, const FString& Filename, const TCHAR* Parms, FFeedbackContext* Warn, bool& bOutOperationCanceled)
{
	UImgMediaSource* MediaSource = NewObject<UImgMediaSource>(InParent, InClass, InName, Flags);
	MediaSource->SetSequencePath(FPaths::GetPath(CurrentFilename));

	return MediaSource;
}

