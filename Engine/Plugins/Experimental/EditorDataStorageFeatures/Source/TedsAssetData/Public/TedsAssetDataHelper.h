// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetViewTypes.h"
#include "Containers/UnrealString.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Misc/Attribute.h"
#include "Styling/SlateColor.h"
#include "Styling/StyleColors.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class SWidget;
struct FSlateBrush;

namespace UE::TedsAssetData
{
	namespace AssetWidgetFactoryHelper
	{
		/** Returns the "General/Cell/Tooltip" widget purpose row. Pure read, no mutation. */
		TEDSASSETDATA_API UE::Editor::DataStorage::RowHandle FindTooltipPurpose(
			UE::Editor::DataStorage::IUiProvider& DataStorageUi);
	}
}

namespace TedsAssetDataHelper
{
	namespace MetaDataNames
	{
		TEDSASSETDATA_API FName GetThumbnailStatusMetaDataName();
		TEDSASSETDATA_API FName GetThumbnailFadeInMetaDataName();
		TEDSASSETDATA_API FName GetThumbnailHintTextMetaDataName();
		TEDSASSETDATA_API FName GetThumbnailRealTimeOnHoveredMetaDataName();
		TEDSASSETDATA_API FName GetThumbnailSizeOffsetMetaDataName();
		TEDSASSETDATA_API FName GetThumbnailCanDisplayEditModePrimitiveTools();
	}

	namespace TableView
	{
		TEDSASSETDATA_API FName GetWidgetTableName();
	}

	/** Closed-folder brush for the given folder type. */
	TEDSASSETDATA_API const FSlateBrush* GetFolderIconBrush(EFolderType FolderType);

	/** Remove all / from the start of InStringToModify */
	TEDSASSETDATA_API FString RemoveSlashFromStart(const FString& InStringToModify);

	/** Remove Last / and successive char from InStringToModify */
	TEDSASSETDATA_API FString RemoveAllFromLastSlash(const FString& InStringToModify);

	/**
	 * Structural row builders for asset data widgets
	 *
	 * Each Make*Row function constructs a ready-to-use Slate widget for one row of an asset data widget.
	 * Use these instead of hand-building SHorizontalBox/STextBlock layouts so every row stays visually consistent: 
	 * font, text/icon colors, and paddings are resolved from the TedsAssetData Slate style set via the supplied StyleName 
	 * Callers only provide the content (label/value/icon); the helper owns the layout and styling.
	 */

	/** Horizontal "Label: Value" row. */
	TEDSASSETDATA_API TSharedRef<SWidget> MakeHorizontalLabelValueRow(
		const FText& Label,
		const TAttribute<FText>& Value,
		FName StyleName);

	/** Vertical "Label" above "Value" row. */
	TEDSASSETDATA_API TSharedRef<SWidget> MakeVerticalLabelValueRow(
		const FText& Label,
		const TAttribute<FText>& Value,
		FName StyleName);

	/** Value-only row  */
	TEDSASSETDATA_API TSharedRef<SWidget> MakeValueRow(
		const TAttribute<FText>& Value,
		FName StyleName);

	/** Icon + value row */
	TEDSASSETDATA_API TSharedRef<SWidget> MakeIconValueRow(
		const FSlateBrush* Icon,
		const FSlateColor& IconColor,
		const TAttribute<FText>& Value,
		FName StyleName);

	/** Icon (with optional overlay badge) + value row */
	TEDSASSETDATA_API TSharedRef<SWidget> MakeIconOverlayValueRow(
		const FSlateBrush* Icon,
		const FSlateBrush* Overlay,
		const FSlateColor& IconColor,
		const TAttribute<FText>& Value,
		FName StyleName);

	namespace UnifiedFavorites
	{
		TEDSASSETDATA_API void RegisterContextMenus();
	}
}
