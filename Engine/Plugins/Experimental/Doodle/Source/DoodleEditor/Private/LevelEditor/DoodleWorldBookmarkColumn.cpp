// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleWorldBookmarkColumn.h"
#include "DoodleEditorStyle.h"
#include "EditorState/WorldEditorState.h"
#include "LevelEditor/DoodleLevelEditorState.h"
#include "Styling/AppStyle.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "WorldBookmark/WorldBookmark.h"

#define LOCTEXT_NAMESPACE "DoodleWorldBookmarkColumn"

namespace UE::Doodle
{
namespace Private
{
namespace
{

const UDoodleLevelEditorState* FindDoodleState(UWorldBookmark* InWorldBookmark)
{
	return InWorldBookmark ? InWorldBookmark->GetEditorState<UDoodleLevelEditorState>() : nullptr;
}

TSharedRef<SWidget> CreateColumnWidget(UWorldBookmark* InWorldBookmark)
{
	return SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SImage)
			.Visibility(TAttribute<EVisibility>::CreateWeakLambda(InWorldBookmark,
				[InWorldBookmark]() -> EVisibility
				{
					const UDoodleLevelEditorState* DoodleState = FindDoodleState(InWorldBookmark);
					return DoodleState ? EVisibility::Visible : EVisibility::Collapsed;
				}))
			.ToolTipText(LOCTEXT("ImageTooltip", "This world bookmark contains a doodle drawing that opens when this bookmark is loaded."))
			.DesiredSizeOverride(FVector2D(16, 16))
			.Image(FEditorStyle::Get().GetBrush("DoodleEditorCommands.ToggleOpenDoodleCanvas"))
			.ColorAndOpacity(FSlateColor::UseForeground())
		];
}

} // Anonymous namespace
} // Private

FName GetWorldBookmarkColumnId()
{
	static const FName Id = "Doodle";
	return Id;
}

UE::WorldBookmark::IWorldBookmarkModule::FColumnEntry MakeWorldBookmarkColumnEntry()
{
	using FColumnContext = UE::WorldBookmark::IWorldBookmarkModule::FColumnContext;
	using FColumnEntry = UE::WorldBookmark::IWorldBookmarkModule::FColumnEntry;

	FColumnEntry ColumnEntry;
	ColumnEntry.Id = GetWorldBookmarkColumnId();
	ColumnEntry.DefaultLabel = LOCTEXT("ColumnDisplayText", "Doodle");
	ColumnEntry.ToolTipText = LOCTEXT("ColumnToolTipText", "Indicates whether the bookmark captured a doodle drawing.");
	ColumnEntry.HeaderIcon = FSlateIcon(FEditorStyle::Get().GetStyleSetName(), "DoodleEditorCommands.ToggleOpenDoodleCanvas");
	ColumnEntry.FixedWidth = 24.0f;
	ColumnEntry.CreateWidget = TDelegate<TSharedRef<SWidget>(const FColumnContext&)>::CreateLambda(
		[](const FColumnContext& InColumnContext) -> TSharedRef<SWidget>
		{
			return Private::CreateColumnWidget(InColumnContext.WorldBookmark);
		});

	return ColumnEntry;
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
