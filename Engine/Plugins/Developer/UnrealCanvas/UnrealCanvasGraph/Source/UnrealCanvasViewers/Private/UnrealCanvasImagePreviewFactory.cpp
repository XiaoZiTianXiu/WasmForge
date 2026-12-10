// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasImagePreviewFactory.h"

#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasImageDecode.h"
#include "SUnrealCanvasImagePreview.h"

FName FUnrealCanvasImagePreviewFactory::StaticFactoryName()
{
	static const FName Name(TEXT("UnrealCanvasImagePreview"));
	return Name;
}

bool FUnrealCanvasImagePreviewFactory::CanPreview(const FUnrealCanvasPreviewContext& Context) const
{
	if (Context.AbsoluteFilePath.IsEmpty())
	{
		return false;
	}

	// The context's extension wins when it has one: a blob-store path is a content hash with no
	// extension, and the caller knows what it fetched.
	const FString Extension = Context.FileExtension.IsEmpty()
		? UnrealCanvasFileTypes::GetExtension(Context.AbsoluteFilePath)
		: Context.FileExtension.ToLower();

	return UnrealCanvasFileTypes::IsDecodableImageExtension(Extension);
}

TSharedRef<SWidget> FUnrealCanvasImagePreviewFactory::MakePreview(const FUnrealCanvasPreviewContext& Context)
{
	return SNew(SUnrealCanvasImagePreview)
		.FilePath(Context.AbsoluteFilePath)
		.MaxDim(Context.DesiredMaxDim)
		// A node tile is a couple of hundred pixels across; a decode failure explained in it would be
		// three illegible words. The maximized view has room to say what went wrong.
		.ShowErrors(Context.DesiredMaxDim <= 0 || Context.DesiredMaxDim >= 512)
		.AllowZoomPan(Context.bAllowNavigation);
}

TSharedPtr<IUnrealCanvasNavigablePreview> FUnrealCanvasImagePreviewFactory::GetNavigation(const TSharedRef<SWidget>& Widget) const
{
	// Sound because the contract is "a widget THIS factory made", and MakePreview above has exactly
	// one return. A host passing something else is a caller bug, not a case to defend against at
	// runtime -- and there is no RTTI to defend with.
	return StaticCastSharedRef<SUnrealCanvasImagePreview>(Widget);
}
