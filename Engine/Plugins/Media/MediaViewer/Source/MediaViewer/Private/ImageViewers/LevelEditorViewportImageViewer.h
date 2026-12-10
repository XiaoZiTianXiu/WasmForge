// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ImageViewers/SceneViewportImageViewer.h"
#include "Library/MediaViewerLibraryItem.h"

namespace UE::MediaViewer::Private
{

class FLevelEditorViewportImageViewer : public FSceneViewportImageViewer
{
public:
	/** ILevelEditor maps the four viewport tabs to 0-3 and files viewports in no tab at all under this. */
	static constexpr int32 StandaloneTabIndex = 4;

	/** Derived from the standalone bucket rather than written out again, a fifth tab having to displace it. */
	static constexpr int32 MaxTabIndex = StandaloneTabIndex;

	struct FItem : public FMediaViewerLibraryItem
	{
		/**
		 * Identifies the viewport "<TabIndex>_<ConfigKey>" names, or an invalid id if it names none.
		 *
		 * Derived from the value alone, so a value always gets the same id, and withheld from a value the
		 * resolver could not use - both apply IsResolvableStringValue, so an id cannot outlive that test.
		 */
		static FGuid GetIdForViewport(const FString& InStringValue);

		/** The open viewport a value names, or null - which unlike an id changes as viewports open and close. */
		static TSharedPtr<FSceneViewport> GetViewportFromStringValue(const FString& InStringValue);

		FItem(const FGuid& InId, const FString& InStringValue);

		FItem(FPrivateToken&& InPrivateToken, const FMediaViewerLibraryItem& InItem);

		virtual ~FItem() override = default;

		//~ Begin FMediaViewerLibraryItem
		virtual FName GetItemType() const override;
		virtual FText GetItemTypeDisplayName() const override;
		virtual FSlateColor GetItemTypeColor() const override;
		virtual TSharedPtr<FSlateBrush> CreateThumbnail() override;
		virtual TSharedPtr<FMediaImageViewer> CreateImageViewer() const override;
		virtual TSharedPtr<FMediaViewerLibraryItem> Clone() const override;
		//~ End FMediaViewerLibraryItem

	protected:
		UTextureRenderTarget2D* CreateRenderTargetThumbnail();
	};

	static const FLazyName ItemTypeName;

	/** InStringValue is "<TabIndex>_<ConfigKey>". @see FLevelEditorViewportGroup::GetLevelEditorViewportItems */
	FLevelEditorViewportImageViewer(const FGuid& InId, const FString& InStringValue);

	//~ Begin FMediaImageViewer
	virtual TSharedPtr<FMediaViewerLibraryItem> CreateLibraryItem() const override;
	//~ End FMediaImageViewer
	
protected:
	FString StringValue;

	//~ Begin FMediaImageViewer
	virtual void PaintImage(FMediaImageSlatePaintParams& InPaintParams, const FMediaImageSlatePaintGeometry& InPaintGeometry) override;
	//~ End FMediaImageViewer
};

} // UE::MediaViewer::Private
