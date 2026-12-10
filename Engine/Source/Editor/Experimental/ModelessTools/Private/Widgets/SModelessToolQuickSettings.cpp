// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SModelessToolQuickSettings.h"

#include "DataStorage/Features.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "InteractiveTool.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "Tools/PropertySetTedsTypes.h"
#include "Tools/PropertySetViews.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SSeparator.h"

#define LOCTEXT_NAMESPACE "SModelessToolQuickSettings"

void SModelessToolQuickSettings::Construct(const FArguments& InArgs)
{
	ToolShutdownButtons = InArgs._ToolShutdownButtons;

	ChildSlot
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		SAssignNew(Container, SHorizontalBox)
	];
}

void SModelessToolQuickSettings::SetActiveTool(UInteractiveTool* Tool)
{
	Container->ClearChildren();
	ActiveTool = Tool;
	QuickSettingsPropertyCount = 0;

	const TSharedRef<SWidget> PropertiesButton =
		SNew(SCheckBox)
		.HAlign(HAlign_Center)
		.Style(FAppStyle::Get(), "DetailsView.SectionButton")
		.ToolTipText(LOCTEXT("PropertiesTooltip", "Properties"))
		.IsChecked_Lambda([this]()
		{
			return bCurrentlyShowingDetailsView ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		})
		.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
		{
			bCurrentlyShowingDetailsView = (State == ECheckBoxState::Checked);
			OnPropertiesButtonPressed.ExecuteIfBound(bCurrentlyShowingDetailsView);
		})
		[
			SNew(SImage)
			.DesiredSizeOverride(FVector2D(20, 20))
			.Image(FAppStyle::GetBrush("EditorViewportToolBar.OptionsDropdown"))
		];

	if (!ToolShutdownButtons.IsValid())
	{
		ToolShutdownButtons = SNullWidget::NullWidget;
	}

	Container->AddSlot()
		.HAlign(HAlign_Center).VAlign(VAlign_Fill).AutoWidth().Padding(6.f, 2.f, 8.f, 2.f)
		[ PropertiesButton ];

	/**
	 * Compose the QS row body via the TEDS-driven helper. The helper enumerates
	 * rows tagged FPropertySetObjectTag and composes per-row property widgets
	 * named in each row's FQuickSettingsPropertyListColumn. The QS bar's
	 * visibility predicate (in EditorModeManager) reads
	 * GetQuickSettingsPropertyCount(), so we mirror the helper's iteration
	 * here to produce that count without duplicating the widget work.
	 */
	using namespace UE::Editor::DataStorage;
	if (ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
	{
		Container->AddSlot()
			.HAlign(HAlign_Center).VAlign(VAlign_Center).AutoWidth()
			[
				UE::ModelessTools::MakeQuickSettingsView(*Storage)
			];

		using namespace UE::Editor::DataStorage::Queries;
		static QueryHandle CountQuery = InvalidQueryHandle;
		if (CountQuery == InvalidQueryHandle)
		{
			CountQuery = Storage->RegisterQuery(
				Select().Where().All<FPropertySetObjectTag>().Compile());
		}

		int32 LocalCount = 0;
		Storage->RunQuery(CountQuery, CreateDirectQueryCallbackBinding(
			[Storage, &LocalCount](IDirectQueryContext& Context, const RowHandle* Rows)
			{
				const int32 N = static_cast<int32>(Context.GetRowCount());
				for (int32 Index = 0; Index < N; ++Index)
				{
					if (const FQuickSettingsPropertyListColumn* QS =
						Storage->GetColumn<FQuickSettingsPropertyListColumn>(Rows[Index]))
					{
						LocalCount += QS->PropertyNames.Num();
					}
				}
			}));
		QuickSettingsPropertyCount = LocalCount;
	}

	Container->AddSlot()
		.HAlign(HAlign_Right).VAlign(VAlign_Center).AutoWidth()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
				.Padding(8.f, 2.f, 8.f, 2.f).HAlign(HAlign_Center).VAlign(VAlign_Fill).AutoWidth()
				[
					SNew(SSeparator)
					.Orientation(Orient_Vertical)
					.Thickness(1.f)
					.ColorAndOpacity(FStyleColors::Hover)
					.SeparatorImage(FAppStyle::GetBrush("ThinLine.Horizontal"))
				]
			+ SHorizontalBox::Slot()
				.Padding(4.f, 0.f, 2.f, 0.f).HAlign(HAlign_Center).VAlign(VAlign_Center).AutoWidth()
				[
					ToolShutdownButtons.ToSharedRef()
				]
		];
}

#undef LOCTEXT_NAMESPACE
