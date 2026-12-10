// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Metadata/MetadataHandler.h"

#if WITH_EDITOR
#include "EditorDialogLibrary.h"
#endif

namespace UE
{

bool ShowMetadataObjects(const FText& InTitle, const TArray<UObject*>& InObjects)
{
#if WITH_EDITOR
	FEditorDialogLibraryObjectDetailsViewOptions Options;
	Options.bShowObjectName = false;
	Options.bAllowResizing = true;
	Options.MinWidth = 400;
	Options.MinHeight = 200;

	return UEditorDialogLibrary::ShowObjectsDetailsView(InTitle, InObjects, Options);
#else
	return false;
#endif
}

}
