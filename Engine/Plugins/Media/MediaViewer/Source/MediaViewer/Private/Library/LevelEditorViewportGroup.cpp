// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Library/LevelEditorViewportGroup.h"

#include "ImageViewers/LevelEditorViewportImageViewer.h"
#include "LevelEditor.h"
#include "Library/MediaViewerLibraryItem.h"
#include "Modules/ModuleManager.h"
#include "Slate/SceneViewport.h"
#include "SLevelViewport.h"

#define LOCTEXT_NAMESPACE "LevelEditorViewportGroup"

namespace UE::MediaViewer::Private
{

FLevelEditorViewportGroup::FLevelEditorViewportGroup(const TSharedRef<IMediaViewerLibrary>& InLibrary)
	: FLevelEditorViewportGroup(InLibrary, FGuid::NewGuid())
{
}

FLevelEditorViewportGroup::FLevelEditorViewportGroup(const TSharedRef<IMediaViewerLibrary>& InLibrary,
	const FGuid& InGuid)
	: FMediaViewerLibraryDynamicGroup(
		InLibrary,
		InGuid,
		LOCTEXT("LevelEditorViewports", "Editor Viewports"),
		LOCTEXT("LevelEditorViewportsTooltip", "The viewports available in the Level Editor."),
		FGenerateItems::CreateStatic(&FLevelEditorViewportGroup::GetLevelEditorViewportItems)
	)
{
}

TArray<TSharedRef<FMediaViewerLibraryItem>> FLevelEditorViewportGroup::GetLevelEditorViewportItems()
{
	TArray<TSharedRef<FMediaViewerLibraryItem>> LevelEditorViewportItems;

	FLevelEditorModule& LevelEditorModule = FModuleManager::Get().GetModuleChecked<FLevelEditorModule>("LevelEditor");

	TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule.GetFirstLevelEditor();

	if (!LevelEditor.IsValid())
	{
		return LevelEditorViewportItems;
	}

	TMap<int32, TArray<TSharedPtr<SLevelViewport>>> Viewports = LevelEditor->GetViewportsByTab();
	
	TSet<FGuid> AddedViewportIds;
	AddedViewportIds.Reserve(Viewports.Num());

	for (const TPair<int32, TArray<TSharedPtr<SLevelViewport>>>& ViewportTabPair : Viewports)
	{
		for (int32 Index = 0; Index < ViewportTabPair.Value.Num(); ++Index)
		{
			TSharedPtr<FSceneViewport> ActiveViewport = ViewportTabPair.Value[Index]->GetSharedActiveViewport();

			if (!ActiveViewport.IsValid())
			{
				continue;
			}

			// A layout keeps a widget for every pane it could show, so the collapsed panes of a
			// maximized layout are reachable here even though they are not real viewports. They
			// report a degenerate size, which is what separates them from the shown ones.
			const FIntPoint Size = ActiveViewport->GetSize();

			if (Size.X < FViewportImageViewer::MinRenderDimension || Size.Y < FViewportImageViewer::MinRenderDimension)
			{
				continue;
			}

			// The resolver matches on the config key, so a viewport without one could only ever produce
			// an entry that never resolves.
			const FName ViewportConfigKey = ViewportTabPair.Value[Index]->GetConfigKey();

			if (ViewportConfigKey.IsNone())
			{
				continue;
			}

			// The tab index is kept with the key because a config key only identifies a viewport
			// within its own tab. @see FLevelEditorViewportImageViewer::FItem::GetViewportFromStringValue
			const FString StringValue = FString::FromInt(ViewportTabPair.Key) + TEXT("_") + ViewportConfigKey.ToString();

			const FGuid ViewportId = FLevelEditorViewportImageViewer::FItem::GetIdForViewport(
				StringValue);

			// Only a value the viewer can resolve gets an id, so this is also what turns away a tab index
			// the value cannot carry back - ILevelEditor caps it well inside what a single character holds,
			// but nothing here relies on it continuing to.
			// @see FLevelEditorViewportImageViewer::MaxTabIndex
			if (!ViewportId.IsValid())
			{
				continue;
			}

			bool bAlreadyInSet = false;
			AddedViewportIds.Add(ViewportId, &bAlreadyInSet);

			if (bAlreadyInSet)
			{
				continue;
			}

			LevelEditorViewportItems.Add(MakeShared<FLevelEditorViewportImageViewer::FItem>(ViewportId, StringValue));
		}
	}

	return LevelEditorViewportItems;
}

} // UE::MediaViewer::Private

#undef LOCTEXT_NAMESPACE
