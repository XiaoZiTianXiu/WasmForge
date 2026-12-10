// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImageViewers/LevelEditorViewportImageViewer.h"

#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "LevelEditor.h"
#include "MediaViewerUtils.h"
#include "Modules/ModuleManager.h"
#include "Slate/SceneViewport.h"
#include "SLevelViewport.h"
#include "Widgets/StrongSlateImageBrush.h"

#define LOCTEXT_NAMESPACE "LevelEditorViewportImageViewer"

namespace UE::MediaViewer::Private
{

namespace LevelEditorViewport
{

	/** Keeps ids derived from a viewport's value clear of those derived for any other item type. */
	constexpr uint64 ViewportIdSeed = 0x4D65646961566965;

	/**
	 * The tab index a value carries, or INDEX_NONE if it does not carry one.
	 *
	 * Falling back to tab 0 would resolve a malformed value against a real tab and hand back whichever
	 * viewport there shared its config key, which is the mis-resolution standalone viewports already had.
	 */
	int32 GetTabIndex(const FString& InValue)
	{
		if (InValue.Len() > 1 && InValue[1] == TEXT('_'))
		{
			const int32 TabIndex = InValue[0] - TEXT('0');

			if (TabIndex >= 0 && TabIndex <= FLevelEditorViewportImageViewer::MaxTabIndex)
			{
				return TabIndex;
			}
		}

		return INDEX_NONE;
	}

	/** Shared by the id and the resolver so that one cannot accept a value the other turns away. */
	bool IsResolvableStringValue(const FString& InValue)
	{
		return GetTabIndex(InValue) != INDEX_NONE && InValue.Len() > 2;
	}

	/** The offset of the config key within a value, once it is known to carry one. */
	constexpr int32 ConfigKeyOffset = 2;

	/**
	 * The viewport's number within its tab, read from the digits its config key ends in, or INDEX_NONE.
	 *
	 * A guess at a viewport's position from the shape of its key, for labelling only - its identity is the
	 * whole key - so a key it cannot read says so rather than answering 0 and naming every such viewport
	 * in a tab identically.
	 */
	int32 GetViewportIndex(const FString& InValue)
	{
		const int32 LastIndex = InValue.Len() - 1;

		for (int32 Index = LastIndex; Index >= 0; --Index)
		{
			if (InValue[Index] >= TEXT('0') && InValue[Index] <= TEXT('9'))
			{
				continue;
			}

			// Ends in no digits at all
			if (Index == LastIndex)
			{
				return INDEX_NONE;
			}

			// We've found a non-number
			return FCString::Atoi(*InValue.Mid(Index + 1));
		}

		// Whole string is a number, or there is no string at all.
		return InValue.IsEmpty() ? INDEX_NONE : FCString::Atoi(*InValue);
	}
}

/** InStringValue is "<TabIndex>_<ConfigKey>". @see FLevelEditorViewportGroup::GetLevelEditorViewportItems */
FText GetViewportDisplayName(const FString& InStringValue)
{
	using namespace LevelEditorViewport;

	if (!IsResolvableStringValue(InStringValue))
	{
		// Nothing to name it after, so show it as it is rather than inventing a tab and a number.
		return FText::FromString(InStringValue);
	}

	// @see FLevelEditorViewportImageViewer::StandaloneTabIndex
	const int32 TabIndex = GetTabIndex(InStringValue);

	const FString TabName = TabIndex == FLevelEditorViewportImageViewer::StandaloneTabIndex
		? FString(TEXT("Standalone"))
		: FString(TEXT("Tab")) + FString::FromInt(TabIndex + 1);

	// A convenience rather than an identity: two keys ending in the same digits earn the same name. The
	// tooltip carries the whole key, which is what tells any two rows apart.
	const int32 ViewportIndex = GetViewportIndex(InStringValue);

	const FString ViewportName = ViewportIndex == INDEX_NONE
		? InStringValue.Mid(ConfigKeyOffset)
		: FString(TEXT("Viewport")) + FString::FromInt(ViewportIndex + 1);

	return FText::FromString(TabName + TEXT(":") + ViewportName);
}

/** InStringValue is "<TabIndex>_<ConfigKey>". @see FLevelEditorViewportGroup::GetLevelEditorViewportItems */
FText GetViewportTooltip(const FString& InStringValue)
{
	using namespace LevelEditorViewport;

	if (!IsResolvableStringValue(InStringValue))
	{
		return FText::GetEmpty();
	}

	// Two viewports can share a display name, so the key that does identify one belongs here.
	return FText::FromString(InStringValue.Mid(ConfigKeyOffset));
}

const FLazyName FLevelEditorViewportImageViewer::ItemTypeName = TEXT("LevelEditorViewport");

FGuid FLevelEditorViewportImageViewer::FItem::GetIdForViewport(const FString& InStringValue)
{
	using namespace LevelEditorViewport;

	// Only a value the resolver can use gets an id, or the result is an item that looks fine and never
	// resolves.
	if (IsResolvableStringValue(InStringValue))
	{
		// The whole value, not the tab index and its trailing digits: reducing it to a slot in a fixed
		// table handed one id to two viewports whose keys agreed on those digits, and the group dropped
		// all but the first as a duplicate.
		return FGuid::NewDeterministicGuid(InStringValue, ViewportIdSeed);
	}

	// Not a fresh id, which would also take a different one every time it was asked for.
	return FGuid();
}

TSharedPtr<FSceneViewport> FLevelEditorViewportImageViewer::FItem::GetViewportFromStringValue(const FString& InStringValue)
{
	using namespace LevelEditorViewport;

	if (!IsResolvableStringValue(InStringValue))
	{
		return nullptr;
	}

	FLevelEditorModule& LevelEditorModule = FModuleManager::Get().GetModuleChecked<FLevelEditorModule>("LevelEditor");

	TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule.GetFirstLevelEditor();

	if (!LevelEditor.IsValid())
	{
		return nullptr;
	}

	TMap<int32, TArray<TSharedPtr<SLevelViewport>>> Viewports = LevelEditor->GetViewportsByTab();

	const TArray<TSharedPtr<SLevelViewport>>* TabViewports = Viewports.Find(GetTabIndex(InStringValue));

	if (!TabViewports)
	{
		return nullptr;
	}

	// Resolved once rather than rebuilding each viewport's key to compare against, this running every
	// frame from PaintImage while a viewer waits to re-acquire a viewport.
	const FName TargetConfigKey(*InStringValue.Mid(ConfigKeyOffset), FNAME_Find);

	if (TargetConfigKey.IsNone())
	{
		return nullptr;
	}

	// A tab's viewports come from a map, so their position in the array is not their viewport index.
	for (const TSharedPtr<SLevelViewport>& Viewport : *TabViewports)
	{
		if (Viewport.IsValid() && Viewport->GetConfigKey() == TargetConfigKey)
		{
			return Viewport->GetSharedActiveViewport();
		}
	}

	return nullptr;
}

// Transient: the dynamic group produces an item for every viewport open each time it regenerates, so a
// restored entry would either duplicate one of those or name a viewport that no longer exists.
FLevelEditorViewportImageViewer::FItem::FItem(const FGuid& InId, const FString& InStringValue)
	: FMediaViewerLibraryItem(InId, GetViewportDisplayName(InStringValue), GetViewportTooltip(InStringValue), /* Transient */ true, InStringValue)
{
}

FLevelEditorViewportImageViewer::FItem::FItem(FPrivateToken&& InPrivateToken, const FMediaViewerLibraryItem& InItem)
	: FMediaViewerLibraryItem(InItem.GetId(), InItem.Name, InItem.ToolTip, /* Transient */ true, InItem.GetStringValue())
{
}

FName FLevelEditorViewportImageViewer::FItem::GetItemType() const
{
	return FLevelEditorViewportImageViewer::ItemTypeName;
}

FSlateColor FLevelEditorViewportImageViewer::FItem::GetItemTypeColor() const
{
	return GetClassColor(UWorld::StaticClass());
}

FText FLevelEditorViewportImageViewer::FItem::GetItemTypeDisplayName() const
{
	return LOCTEXT("LevelEditorViewport", "Level Editor Viewport");
}

UTextureRenderTarget2D* FLevelEditorViewportImageViewer::FItem::CreateRenderTargetThumbnail()
{
	if (StringValue.IsEmpty())
	{
		return nullptr;
	}

	TSharedPtr<FSceneViewport> Viewport = GetViewportFromStringValue(StringValue);

	if (!Viewport.IsValid())
	{
		return nullptr;
	}

	// Nothing to copy from yet, so skip the thumbnail rather than the item itself.
	const FIntPoint ViewportSize = Viewport->GetSize();

	if (ViewportSize.X < MinRenderDimension || ViewportSize.Y < MinRenderDimension)
	{
		return nullptr;
	}

	// Sized to the viewport, not to a thumbnail: AddDrawTexturePass resolves to a texel copy when the
	// formats match, so a smaller target would take the top-left corner instead of a scaled-down image.
	// Slate scales the result down when it paints it. The cost is a viewport-sized render target per row,
	// which a filtered draw would avoid - but the helpers for one live in the Renderer module this plugin
	// does not depend on.
	UTextureRenderTarget2D* RenderTarget = FMediaViewerUtils::CreateRenderTarget(ViewportSize, /* Transparent */ false);

	RenderViewport(
		Viewport.ToSharedRef(),
		TNotNull<UTextureRenderTarget2D*>(RenderTarget),
		FRenderComplete()
	);

	return RenderTarget;
}

TSharedPtr<FSlateBrush> FLevelEditorViewportImageViewer::FItem::CreateThumbnail()
{
	UTextureRenderTarget2D* RenderTarget = CreateRenderTargetThumbnail();

	if (!RenderTarget)
	{
		return nullptr;
	}

	TSharedRef<FSlateImageBrush> ThumbnailBrush = MakeShared<FStrongSlateImageBrush>(RenderTarget, FVector2D(RenderTarget->GetSurfaceWidth(), RenderTarget->GetSurfaceHeight()));

	return ThumbnailBrush;
}

TSharedPtr<FMediaImageViewer> FLevelEditorViewportImageViewer::FItem::CreateImageViewer() const
{
	if (StringValue.IsEmpty())
	{
		return nullptr;
	}

	// Without an id there is no viewport this names, and minting one produces a viewer that stays blank.
	if (!Id.IsValid())
	{
		return nullptr;
	}

	return MakeShared<FLevelEditorViewportImageViewer>(Id, StringValue);
}

TSharedPtr<FMediaViewerLibraryItem> FLevelEditorViewportImageViewer::FItem::Clone() const
{
	if (StringValue.IsEmpty())
	{
		return nullptr;
	}

	return MakeShared<FLevelEditorViewportImageViewer::FItem>(FPrivateToken(), *this);
}

FLevelEditorViewportImageViewer::FLevelEditorViewportImageViewer(const FGuid& InId, const FString& InStringValue)
	: FSceneViewportImageViewer(InId, FItem::GetViewportFromStringValue(InStringValue), GetViewportDisplayName(InStringValue))
	, StringValue(InStringValue)
{
}

TSharedPtr<FMediaViewerLibraryItem> FLevelEditorViewportImageViewer::CreateLibraryItem() const
{
	return MakeShared<FItem>(ImageInfo.Id, StringValue);
}

void FLevelEditorViewportImageViewer::PaintImage(FMediaImageSlatePaintParams& InPaintParams, const FMediaImageSlatePaintGeometry& InPaintGeometry)
{
	if (ViewportSettings.bRealTime && !GetViewport().IsValid())
	{
		if (StringValue.IsEmpty())
		{
			return;
		}

		TSharedPtr<FSceneViewport> NewViewport = FItem::GetViewportFromStringValue(StringValue);

		if (!NewViewport.IsValid())
		{
			return;
		}

		SetViewport(NewViewport);
	}

	FSceneViewportImageViewer::PaintImage(InPaintParams, InPaintGeometry);
}

} // UE::MediaViewer::Private

#undef LOCTEXT_NAMESPACE
