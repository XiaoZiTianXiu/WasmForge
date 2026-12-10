// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleWorldBookmarkShareTarget.h"
#include "AssetToolsModule.h"
#include "DoodleLevelEditorState.h"
#include "EditorViewportClient.h"
#include "Factories/Factory.h"
#include "Modes/DoodleEditorDefaultMode.h"
#include "SEditorViewport.h"
#include "Share/DoodleEditorShareRequest.h"
#include "Styling/SlateIconFinder.h"
#include "UObject/Class.h"
#include "Viewport/DoodleEditorViewportFunctions.h"
#include "WorldBookmark/WorldBookmark.h"

#define LOCTEXT_NAMESPACE "DoodleWorldBookmarkShareTarget"

namespace UE::Doodle
{

FShareTargetMetadata FShareTargetWorldBookmark::GetMetadata() const
{
	return
		{
			.Name        = "WorldBookmark",
			.DisplayName = LOCTEXT("WorldBookmarkDisplayName", "Save Drawing with World Bookmark"),
			.ToolTip     = LOCTEXT("WorldBookmarkTooltip", "Saves the drawing with a new World Bookmark"),
			.Icon        = FSlateIconFinder::FindIconForClass(UWorldBookmark::StaticClass()),
			.Category    = EShareTargetCategory::Apps,
		};
}

bool FShareTargetWorldBookmark::IsCompatible(const FShareRequest& InRequest) const
{
	if (!FAssetToolsModule::GetModule().Get().IsAssetClassSupported(UWorldBookmark::StaticClass()))
	{
		return false;
	}

	// World Bookmarks save the drawing of the default mode
	if (!InRequest.CastActiveMode<FDefaultMode>().IsValid())
	{
		return false;
	}

	// World Bookmarks should only apply to Doodle canvases opened in the level editor.
	if (TSharedPtr<const SEditorViewport> Viewport = FindEditorViewport(InRequest))
	{
		const TSharedPtr<FEditorViewportClient> ViewportClient = Viewport->GetViewportClient();
		return ViewportClient.IsValid() && ViewportClient->IsLevelEditorClient();
	}
	return false;
}

bool FShareTargetWorldBookmark::Share(const FShareRequest& InRequest)
{
	IAssetTools& AssetTools = FAssetToolsModule::GetModule().Get();

	const TArray<UFactory*> AssetFactories = AssetTools.GetNewAssetFactories();
	UFactory* const* const WorldBookmarkFactory = AssetFactories.FindByPredicate(
		[WorldBookmarkClass=UWorldBookmark::StaticClass()](UFactory* InFactory)
		{
			return InFactory && InFactory->GetSupportedClass() == WorldBookmarkClass;
		});

	if (!WorldBookmarkFactory || !ensure(*WorldBookmarkFactory))
	{
		return false;
	}

	FDoodleLevelEditorStateCaptureScope CaptureScope(FindEditorViewport(InRequest));

	// NOTE: UAssetToolsImpl::CreateAssetWithDialog adds a FGCObjectScopeGuard to the passed factory object.
	UObject* const Object = AssetTools.CreateAssetWithDialog(UWorldBookmark::StaticClass()
		, *WorldBookmarkFactory
		, "UE::Doodle::FShareTargetWorldBookmark");

	return Object != nullptr;
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
