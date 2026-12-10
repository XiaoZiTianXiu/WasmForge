// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SModelessSectionedDetailsView.h"

#include "DataStorage/Features.h"
#include "DetailsViewArgs.h"
#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "IDetailsView.h"
#include "InteractiveTool.h"
#include "Modules/ModuleManager.h"
#include "ObjectEditorUtils.h"
#include "PropertyEditorDelegates.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleColors.h"
#include "Tools/PropertyOverrideRegistry.h"
#include "Tools/PropertySetTedsTypes.h"
#include "Tools/PropertySetViews.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "ViewportPanelStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/ModelessDetailsSections.h"
#include "Widgets/ModelessSectionedDetailCustomization.h"
#include "Widgets/ModelessToolCompletionButtons.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ModelessSectionedDetailsView"

DEFINE_LOG_CATEGORY(LogModelessSectionedDetails);

namespace UE::ModelessTools
{

namespace
{
	static const FName AllSectionsName = FName(TEXT("All"));

	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	/**
	 * Walk every TEDS row tagged FPropertySetObjectTag and gather the carried
	 * UObject pointers (the property-set instances) along with their owning
	 * UInteractiveTool weak pointers from FOwnerToolColumn and a copy of the
	 * row's FPropertyOverrideMapColumn for the customization adapter.
	 */
	struct FResolvedPropertySetRow
	{
		UObject* PropertySet = nullptr;
		TWeakObjectPtr<UInteractiveTool> OwnerTool;
		FPropertyOverrideMapColumn OverrideMap;
	};

	TArray<FResolvedPropertySetRow> ResolvePropertySetRows(ICoreProvider& Storage)
	{
		TArray<RowHandle> Rows;
		const QueryHandle Query = GetEnumerateRowsQuery(Storage);
		if (Query == InvalidQueryHandle)
		{
			return {};
		}
		Storage.RunQuery(Query, CreateDirectQueryCallbackBinding(
			[&Rows](IDirectQueryContext& Context, const RowHandle* RowPtr)
			{
				const int32 Count = static_cast<int32>(Context.GetRowCount());
				Rows.Reserve(Rows.Num() + Count);
				for (int32 Index = 0; Index < Count; ++Index)
				{
					Rows.Add(RowPtr[Index]);
				}
			}));

		TArray<FResolvedPropertySetRow> Result;
		Result.Reserve(Rows.Num());
		for (RowHandle Row : Rows)
		{
			FTypedElementUObjectColumn* ObjectColumn = Storage.GetColumn<FTypedElementUObjectColumn>(Row);
			UObject* PropertySet = ObjectColumn ? ObjectColumn->Object.Get() : nullptr;
			if (PropertySet == nullptr)
			{
				continue;
			}
			FResolvedPropertySetRow Resolved;
			Resolved.PropertySet = PropertySet;
			if (FOwnerToolColumn* ToolColumn = Storage.GetColumn<FOwnerToolColumn>(Row))
			{
				Resolved.OwnerTool = ToolColumn->Tool;
			}
			if (FPropertyOverrideMapColumn* MapColumn = Storage.GetColumn<FPropertyOverrideMapColumn>(Row))
			{
				/**
				 * Snapshot the override map by copy so the lambda capturing it
				 * outlives any future row mutation. The map is small (TMap of
				 * a few generators) and immutable per-tool-session.
				 */
				Resolved.OverrideMap.Generators = MapColumn->Generators;
			}
			Result.Add(MoveTemp(Resolved));
		}
		return Result;
	}

	/**
	 * Walk every resolved row and dedupe section names in first-discovery
	 * order. Categories with no FModelessDetailsSections mapping are dropped
	 * here (the All tab covers them).
	 */
	TArray<FName> GatherSectionNames(const TArray<FResolvedPropertySetRow>& Rows)
	{
		TArray<FName> Order;
		TSet<FName> Seen;
		for (const FResolvedPropertySetRow& Row : Rows)
		{
			if (Row.PropertySet == nullptr)
			{
				continue;
			}
			const FName PropSetName(Row.PropertySet->GetClass()->GetFName());
			const TMap<FName, FName> SectionMap =
				FModelessDetailsSections::Get()->GetSectionMappings(PropSetName);
			for (const TPair<FName, FName>& Mapping : SectionMap)
			{
				if (!Seen.Contains(Mapping.Value))
				{
					Seen.Add(Mapping.Value);
					Order.Add(Mapping.Value);
				}
			}
		}
		return Order;
	}
}

void SModelessSectionedDetailsView::Construct(const FArguments& InArgs)
{
	WeakToolsContext = InArgs._ToolsContext;
	CompletionButtonVisibilityAttr = InArgs._CompletionButtonVisibility;

	/**
	 * Build the IDetailsView once at Construct. Subsequent tool changes drive
	 * SetObjects / RegisterInstancedCustomPropertyLayout / ForceRefresh on the
	 * same instance so column-width state and scroll position persist across
	 * tool changes within a session.
	 *
	 * bShowSectionSelector is OFF -- our tab strip drives section filtering
	 * externally via ShouldForceHideProperty (Path B).
	 */
	FDetailsViewArgs Args;
	Args.bAllowSearch = false;
	Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	Args.bHideSelectionTip = true;
	Args.DefaultsOnlyVisibility = EEditDefaultsOnlyNodeVisibility::Automatic;
	Args.bShowOptions = false;
	Args.bShowSectionSelector = false;
	Args.bAllowMultipleTopLevelObjects = true;
	Args.ShouldForceHideProperty.BindSP(this, &SModelessSectionedDetailsView::ShouldHideProperty);

	FPropertyEditorModule& PropertyEditor =
		FModuleManager::Get().LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	DetailsView = PropertyEditor.CreateDetailView(Args);

	/**
	 * Tool-name header is bound to ActiveToolName via TAttribute so SetActiveTool
	 * / ClearActiveTool can refresh the label without rebuilding the tree.
	 */
	TAttribute<FText> ToolNameAttr = TAttribute<FText>::CreateLambda([this]()
	{
		return ActiveToolName;
	});

	const TSharedPtr<ISlateStyle> StylePtr = FViewportPanelStyle::Get();
	const ISlateStyle* Style = StylePtr.Get();

	ChildSlot
	.HAlign(HAlign_Fill)
	.VAlign(VAlign_Fill)
	[
		SNew(SVerticalBox)

		/**
		 * Tool-name header. Mirrors mesh terrain's
		 * SSectionedDetailsViewWidget.cpp:50-103 layout: an SHorizontalBox
		 * with [icon | name] on the left and completion-buttons-or-close on
		 * the right. No wrapping SBorder so the rounded outer panel brush
		 * shows through at the top corners.
		 *
		 * Tool icon is a placeholder for now -- modeless tools don't yet
		 * carry an FSlateBrush. The SImage with a null brush takes no visible
		 * space; when a tool icon source lands the slot is ready.
		 */
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(8.f, 4.f, 2.f, 4.f))
		[
			SNew(SHorizontalBox)

			/** Left: icon + name. */
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.FillWidth(1.0f)
			.HAlign(HAlign_Left)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Image(static_cast<const FSlateBrush*>(nullptr))
					.DesiredSizeOverride(FVector2D(20.f, 20.f))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
				+ SHorizontalBox::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.Padding(FMargin(4.f, 0.f, 4.f, 0.f))
				[
					SNew(STextBlock)
					.Text(ToolNameAttr)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Clipping(EWidgetClipping::ClipToBounds)
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
				]
			]

			/**
			 * Right: completion buttons (Accept/Cancel/Complete). Visibility
			 * is caller-driven via CompletionButtonVisibilityAttr; when
			 * Collapsed the slot takes no width. A close-button fallback
			 * for the collapsed case is deferred (header enrichment gap from
			 * sectioned-panel-gaps.md).
			 */
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.Visibility(CompletionButtonVisibilityAttr)
				[
					MakeToolCompletionButtons(WeakToolsContext)
				]
			]
		]

		/** Thin separator under the header, mesh terrain parity. */
		+ SVerticalBox::Slot()
		.AutoHeight()
		.MaxHeight(1.f)
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		.Padding(0.f)
		[
			SNew(SSeparator)
			.Orientation(Orient_Horizontal)
			.Thickness(1.f)
			.ColorAndOpacity(FStyleColors::Background)
			.SeparatorImage(FAppStyle::GetBrush("ThinLine.Horizontal"))
		]

		/**
		 * Section tab strip. Plain slot per mesh terrain parity (no
		 * HAlign/VAlign override, no Padding -- the SHorizontalBox auto-sizes
		 * to its tab content).
		 */
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(TabStripBox, SHorizontalBox)
		]

		/**
		 * Body: switcher between deselected placeholder and the IDetailsView.
		 * Plain slot (no FillHeight) per mesh terrain parity -- the body is
		 * content-sized by the IDetailsView's desired height. Empty area
		 * below the last row stays transparent so the outer rounded brush's
		 * bottom-corner curves show through.
		 */
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SWidgetSwitcher)
			.WidgetIndex_Lambda([this]() { return GetBodyWidgetIndex(); })

			/** Index 0: deselected placeholder. */
			+ SWidgetSwitcher::Slot()
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("DeselectedSection", "Select a section"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]

			/**
			 * Index 1: IDetailsView body. No wrapping SBorder -- the engine
			 * IDetailsView paints its own row chrome, and the area outside its
			 * rows stays transparent so the outer rounded panel brush shows
			 * through at the bottom corner curves. Mirrors mesh terrain's
			 * pattern at SDetailsViewPropertiesSection.cpp:240-247
			 * (IDetailsView placed directly into the Container slot, no
			 * backdrop SBorder).
			 */
			+ SWidgetSwitcher::Slot()
			[
				DetailsView.ToSharedRef()
			]
		]
	];
}

void SModelessSectionedDetailsView::SetActiveTool(UInteractiveTool* Tool)
{
	WeakActiveTool = Tool;
	if (Tool != nullptr)
	{
		FText DisplayName = Tool->GetToolInfo().ToolDisplayName;
		if (DisplayName.IsEmpty())
		{
			DisplayName = Tool->GetClass()->GetDisplayNameText();
		}
		ActiveToolName = DisplayName;
	}
	else
	{
		ActiveToolName = FText::GetEmpty();
	}

	ApplyActiveTool();
}

void SModelessSectionedDetailsView::ClearActiveTool()
{
	WeakActiveTool = nullptr;
	ActiveToolName = FText::GetEmpty();
	UnregisterCustomizations();
	if (DetailsView.IsValid())
	{
		DetailsView->SetObjects(TArray<UObject*>());
	}
	if (TabStripBox.IsValid())
	{
		TabStripBox->ClearChildren();
	}
}

void SModelessSectionedDetailsView::RefreshProperties()
{
	ApplyActiveTool();
}

void SModelessSectionedDetailsView::ApplyActiveTool()
{
	if (!DetailsView.IsValid())
	{
		return;
	}

	UnregisterCustomizations();

	UInteractiveTool* Tool = WeakActiveTool.Get();
	if (Tool == nullptr)
	{
		DetailsView->SetObjects(TArray<UObject*>());
		if (TabStripBox.IsValid())
		{
			TabStripBox->ClearChildren();
		}
		return;
	}

	ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
	if (Storage == nullptr)
	{
		DetailsView->SetObjects(Tool->GetToolProperties(true));
		return;
	}

	const TArray<FResolvedPropertySetRow> Rows = ResolvePropertySetRows(*Storage);

	/**
	 * Register an instanced customization per property-set class. The lambda
	 * captures a weak tool pointer + a snapshot of the row's override map; the
	 * customization is reconstructed every time the IDetailsView rebuilds the
	 * layout, but the captures are immutable across rebuilds for a given tool
	 * session. Multiple rows of the same class merge into the same registration
	 * (the second registration overwrites the first; today that's a non-issue
	 * since one tool at a time means one row per class).
	 */
	TArray<UObject*> Objects;
	Objects.Reserve(Rows.Num());
	for (const FResolvedPropertySetRow& Row : Rows)
	{
		if (Row.PropertySet == nullptr)
		{
			continue;
		}
		UClass* PropertySetClass = Row.PropertySet->GetClass();
		Objects.Add(Row.PropertySet);

		TWeakObjectPtr<UInteractiveTool> WeakTool = Row.OwnerTool;
		FPropertyOverrideMapColumn OverrideMapCopy = Row.OverrideMap;

		DetailsView->RegisterInstancedCustomPropertyLayout(
			PropertySetClass,
			FOnGetDetailCustomizationInstance::CreateLambda(
				[WeakTool, OverrideMap = MoveTemp(OverrideMapCopy)]() -> TSharedRef<IDetailCustomization>
				{
					return FModelessSectionedDetailCustomization::Make(WeakTool, OverrideMap);
				}));

		RegisteredCustomizationClasses.Add(TWeakObjectPtr<UClass>(PropertySetClass));
	}

	DetailsView->SetObjects(Objects);

	/**
	 * Reset to AllSectionsName if the current selection vanished after a tool
	 * change. NAME_None is the explicit deselected sentinel and stays put.
	 */
	const TArray<FName> SectionNames = GatherSectionNames(Rows);
	if (!ActiveSection.IsNone() && ActiveSection != AllSectionsName && !SectionNames.Contains(ActiveSection))
	{
		ActiveSection = AllSectionsName;
	}

	RebuildTabStrip();
	DetailsView->ForceRefresh();
}

void SModelessSectionedDetailsView::UnregisterCustomizations()
{
	if (!DetailsView.IsValid())
	{
		return;
	}
	for (const TWeakObjectPtr<UClass>& WeakClass : RegisteredCustomizationClasses)
	{
		if (UClass* Class = WeakClass.Get())
		{
			DetailsView->UnregisterInstancedCustomPropertyLayout(Class);
		}
	}
	RegisteredCustomizationClasses.Reset();
}

void SModelessSectionedDetailsView::RebuildTabStrip()
{
	if (!TabStripBox.IsValid())
	{
		return;
	}
	TabStripBox->ClearChildren();

	const TSharedPtr<ISlateStyle> StylePtr = FViewportPanelStyle::Get();
	const ISlateStyle* Style = StylePtr.Get();

	auto AddTab = [this, Style](FName SectionName, FText Label)
	{
		TabStripBox->AddSlot()
		.AutoWidth()
		.Padding(2.f, 0.f)
		[
			SNew(SCheckBox)
			.Padding(4.f)
			.HAlign(HAlign_Left)
			.Style(Style, "ViewportPanel.TabToggleButton")
			.IsChecked_Lambda([this, SectionName]()
			{
				return ActiveSection == SectionName ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			})
			.OnCheckStateChanged_Lambda([this, SectionName](ECheckBoxState NewState)
			{
				/**
				 * Tabs are deselectable: clicking the active tab clears the
				 * selection (NAME_None sentinel) and the body switches to the
				 * placeholder. Clicking a different tab swaps the selection.
				 */
				if (NewState == ECheckBoxState::Checked)
				{
					if (ActiveSection != SectionName)
					{
						OnTabClicked(SectionName);
					}
				}
				else if (NewState == ECheckBoxState::Unchecked && ActiveSection == SectionName)
				{
					OnTabClicked(SectionName);
				}
			})
			[
				SNew(STextBlock)
				.Text(Label)
			]
		];
	};

	AddTab(AllSectionsName, LOCTEXT("AllTab", "All"));

	ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
	if (Storage != nullptr)
	{
		const TArray<FResolvedPropertySetRow> Rows = ResolvePropertySetRows(*Storage);
		const TArray<FName> SectionNames = GatherSectionNames(Rows);
		for (const FName& SectionName : SectionNames)
		{
			AddTab(SectionName, FText::FromString(FName::NameToDisplayString(SectionName.ToString(), false)));
		}
	}
}

void SModelessSectionedDetailsView::OnTabClicked(FName SectionName)
{
	if (ActiveSection == SectionName)
	{
		ActiveSection = NAME_None;
	}
	else
	{
		ActiveSection = SectionName;
	}
	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}
}

int32 SModelessSectionedDetailsView::GetBodyWidgetIndex() const
{
	return ActiveSection.IsNone() ? 0 : 1;
}

bool SModelessSectionedDetailsView::ShouldHideProperty(const TSharedRef<IPropertyHandle>& Handle) const
{
	/**
	 * Deselected: hide everything. The SWidgetSwitcher swaps to the placeholder
	 * widget so the IDetailsView is not even visible, but the lambda still
	 * fires during the partial paint -- return true defensively.
	 */
	if (ActiveSection.IsNone())
	{
		return true;
	}

	/** All sections: show every property. */
	if (ActiveSection == AllSectionsName)
	{
		return false;
	}

	FProperty* Property = Handle->GetProperty();
	if (Property == nullptr)
	{
		return true;
	}

	/**
	 * Key the section lookup by the concrete property-set class, matching how
	 * GatherSectionNames builds the tab strip (Row.PropertySet->GetClass()).
	 * Property->GetOwnerStruct() returns the declaring base class, which would
	 * miss the leaf-class mapping for inherited properties and hide them.
	 */
	TArray<UObject*> OuterObjects;
	Handle->GetOuterObjects(OuterObjects);
	if (OuterObjects.Num() == 0 || OuterObjects[0] == nullptr)
	{
		return true;
	}

	const FName Category = FObjectEditorUtils::GetCategoryFName(Property);
	const TMap<FName, FName> SectionMap =
		FModelessDetailsSections::Get()->GetSectionMappings(OuterObjects[0]->GetClass()->GetFName());
	const FName* SectionName = SectionMap.Find(Category);
	if (SectionName == nullptr)
	{
		return true;
	}

	return *SectionName != ActiveSection;
}

}

#undef LOCTEXT_NAMESPACE
