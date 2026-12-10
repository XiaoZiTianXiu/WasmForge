// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCompositePanelLayerTree.h"

#include "CompositeActor.h"
#include "CompositeAnalytics.h"
#include "CompositeEditorCommands.h"
#include "CompositeEditorLibrary.h"
#include "CompositeEditorUtils.h"
#include "UI/CompositeEditorPanelWorld.h"
#include "CompositeLayerPassListOwner.h"
#include "CompositePlatePassListOwner.h"
#include "Layers/CompositeLayerPlate.h"
#include "CompositePassMenuUtils.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Factories.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "LevelEditor.h"
#include "LevelEditorSubsystem.h"
#include "Materials/MaterialParameterCollection.h"
#include "ScopedTransaction.h"
#include "SPositiveActionButton.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Filters/SBasicFilterBar.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformApplicationMisc.h"
#include "CompositeEditorStyle.h"
#include "MediaProfileMenus.h"
#include "Rendering/DrawElementTypes.h"
#include "Layers/CompositeLayerBase.h"
#include "Passes/CompositePassDistortion.h"
#include "Layers/CompositeLayerPlate.h"
#include "SLevelViewport.h"
#include "Templates/Greater.h"
#include "Styling/SlateIconFinder.h"
#include "Styling/StyleColors.h"
#include "Styling/ToolBarStyle.h"
#include "UObject/Class.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STreeView.h"

#define LOCTEXT_NAMESPACE "SCompositePanelLayerTree"

namespace CompositePanelLayerTree
{
	static const FName LayerTreeColumn_Active = "Active";
	static const FName LayerTreeColumn_Enabled = "Enabled";
	static const FName LayerTreeColumn_Solo = "Solo";
	static const FName LayerTreeColumn_Name = "Name";
	static const FName LayerTreeColumn_Type = "Type";
	static const FName LayerTreeColumn_Operation = "Operation";

	/** Height of the row between a plate's layer passes and media passes, kept small but still easy to drop onto */
	static constexpr float PassListHeaderRowHeight = 18.0f;

	/** True if any of Plates is currently a layer of its composite actor, e.g. after an undo restored it. */
	static bool IsAnyPlateRegistered(TConstArrayView<TWeakObjectPtr<UCompositeLayerPlate>> Plates)
	{
		for (const TWeakObjectPtr<UCompositeLayerPlate>& WeakPlate : Plates)
		{
			const UCompositeLayerPlate* Plate = WeakPlate.Get();
			if (!Plate)
			{
				continue;
			}

			const ACompositeActor* CompositeActor = Plate->GetTypedOuter<ACompositeActor>();
			if (IsValid(CompositeActor) && CompositeActor->GetCompositeLayers().Contains(Plate))
			{
				return true;
			}
		}

		return false;
	}

	/** The last cut, shared by every panel instance like the clipboard itself, and kept when a panel closes. */
	struct FPendingCut
	{
		/** Clipboard text written by the cut. Pasting it can move the cut plates' mesh ownership. */
		FString ClipboardText;

		/** Plates removed by the cut. Ownership cannot move while any of them is registered again (the cut was undone). */
		TArray<TWeakObjectPtr<UCompositeLayerPlate>> CutPlates;

		/** Plates that took ownership from the cut. A later paste copies unless these were removed (the paste was undone). */
		TArray<TWeakObjectPtr<UCompositeLayerPlate>> PastedPlates;

		void Reset()
		{
			ClipboardText.Reset();
			CutPlates.Reset();
			PastedPlates.Reset();
		}
	};

	static FPendingCut& GetPendingCut()
	{
		static FPendingCut PendingCut;
		return PendingCut;
	}
}

/** Toolbar combo button that opens a radio menu of ECompositeMeshVisualizationMode entries. */
class SCompositeMeshVisualizationToolBarButton : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_RetVal(TSharedRef<SWidget>, FOnGetMenuContent)

	SLATE_BEGIN_ARGS(SCompositeMeshVisualizationToolBarButton) : _IconBrush(nullptr) {}
		SLATE_ARGUMENT(FText, ToolTipText)
		SLATE_ARGUMENT(const FSlateBrush*, IconBrush)
		SLATE_ATTRIBUTE(FSlateColor, IconColor)
		SLATE_EVENT(FOnGetMenuContent, OnGetMenuContent)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		OnGetMenuContent = InArgs._OnGetMenuContent;

		SetToolTipText(InArgs._ToolTipText);

		// Compose a combo style whose outer button uses the raised (transparent-normal) button style so the
		// background brightness matches the pilot toggle next to it.
		const FToolBarStyle& RaisedToolbarStyle = FAppStyle::Get().GetWidgetStyle<FToolBarStyle>("ViewportToolbar.Raised");
		ComboStyle = FComboButtonStyle(RaisedToolbarStyle.ComboButtonStyle)
			.SetButtonStyle(RaisedToolbarStyle.ButtonStyle);

		ChildSlot
		[
			SNew(SComboButton)
			.ContentPadding(FMargin(2.0f, 4.0f))
			.ComboButtonStyle(&ComboStyle)
			.HasDownArrow(true)
			.OnGetMenuContent(this, &SCompositeMeshVisualizationToolBarButton::HandleGetMenuContent)
			.ButtonContent()
			[
				SNew(SImage)
				.Image(InArgs._IconBrush)
				.ColorAndOpacity(InArgs._IconColor)
			]
		];
	}

private:
	TSharedRef<SWidget> HandleGetMenuContent()
	{
		return OnGetMenuContent.IsBound() ? OnGetMenuContent.Execute() : SNullWidget::NullWidget;
	}

	FOnGetMenuContent OnGetMenuContent;

	/** Composed combo style with the raised ButtonStyle grafted onto the raised ComboButtonStyle; storage must outlive the SComboButton. */
	FComboButtonStyle ComboStyle;
};

namespace CompositePanelLayerTree
{
	/** Adds an entry per layer class that can be added: native layer classes first, then Blueprint subclasses after a separator */
	static void FillAddLayerTypeEntries(FMenuBuilder& InMenuBuilder, TFunction<void(const UClass*)> InOnLayerPicked, TFunction<bool()> InCanAddLayer)
	{
		TArray<UClass*> BaseLayerTypes;
		const bool bRecursive = false;
		GetDerivedClasses(UCompositeLayerBase::StaticClass(), BaseLayerTypes, bRecursive);

		auto ShouldSkipClass = [](const UClass* InClass)
		{
			constexpr EClassFlags InvalidClassFlags = CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_Abstract;
			return InClass->HasAnyClassFlags(InvalidClassFlags) ||
				InClass->GetName().StartsWith(TEXT("SKEL_")) ||
				InClass->GetName().StartsWith(TEXT("REINST_"));
		};
	
		// Add the native child classes of UCompositeLayerBase to the menu first
		for (const UClass* BaseLayerType : BaseLayerTypes)
		{
			if (ShouldSkipClass(BaseLayerType))
			{
				continue;
			}
		
			InMenuBuilder.AddMenuEntry(
				BaseLayerType->GetDisplayNameText(),
				BaseLayerType->GetToolTipText(),
				FSlateIconFinder::FindIconForClass(BaseLayerType),
				FUIAction(
					FExecuteAction::CreateLambda([InOnLayerPicked, BaseLayerType] { InOnLayerPicked(BaseLayerType); }),
					FCanExecuteAction::CreateLambda(InCanAddLayer)));
		}
			
		// Add any blueprint derived classes in a new section of the menu
		bool bHasAddedSeparator = false;
		for (const UClass* BaseLayerType : BaseLayerTypes)
		{
			TArray<UClass*> ChildLayerTypes;
			GetDerivedClasses(BaseLayerType, ChildLayerTypes);

			for (const UClass* ChildLayerType : ChildLayerTypes)
			{
				if (ShouldSkipClass(ChildLayerType))
				{
					continue;
				}
			
				if (!bHasAddedSeparator)
				{
					InMenuBuilder.AddSeparator();
					bHasAddedSeparator = true;
				}

				InMenuBuilder.AddMenuEntry(
					ChildLayerType->GetDisplayNameText(),
					ChildLayerType->GetToolTipText(),
					FSlateIconFinder::FindIconForClass(ChildLayerType),
					FUIAction(
						FExecuteAction::CreateLambda([InOnLayerPicked, ChildLayerType] { InOnLayerPicked(ChildLayerType); }),
						FCanExecuteAction::CreateLambda(InCanAddLayer)));
			}
		}
	}
}

/** Toolbar widget that contains filtering, the add button, and the settings button */
class SCompositePanelLayerTreeToolbar : public SCompoundWidget
{
private:
	using FFilterType = SCompositePanelLayerTree::FCompositeActorTreeItemPtr;
	using FCompositeLayersFilter = TTextFilter<FFilterType>;
	
public:
	DECLARE_DELEGATE_OneParam(FOnPilotCameraToggled, bool);
	DECLARE_DELEGATE_OneParam(FOnLayerAdded, const UClass*)
	DECLARE_DELEGATE_OneParam(FOnFillAddPassMenu, FMenuBuilder&)
	DECLARE_DELEGATE_OneParam(FOnMeshVisualizationModeChanged, ECompositeMeshVisualizationMode)

	SLATE_BEGIN_ARGS(SCompositePanelLayerTreeToolbar) {}
		SLATE_ATTRIBUTE(bool, CanAddLayer)
		SLATE_ATTRIBUTE(bool, CanAddPass)
		SLATE_ATTRIBUTE(bool, CanPilotCamera)
		SLATE_ATTRIBUTE(bool, IsPilotingCamera)
		SLATE_ATTRIBUTE(ECompositeMeshVisualizationMode, MeshVisualizationMode)
		SLATE_EVENT(FOnPilotCameraToggled, OnPilotCameraToggled)
		SLATE_EVENT(FOnMeshVisualizationModeChanged, OnMeshVisualizationModeChanged)
		SLATE_EVENT(FSimpleDelegate, OnFilterChanged)
		SLATE_EVENT(FSimpleDelegate, OnCompositeActorAdded)
		SLATE_EVENT(FOnLayerAdded, OnLayerAdded)
		SLATE_EVENT(FOnFillAddPassMenu, OnFillAddPassMenu)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		IsPilotingCamera = InArgs._IsPilotingCamera;
		CanAddLayer = InArgs._CanAddLayer;
		CanAddPass = InArgs._CanAddPass;
		MeshVisualizationMode = InArgs._MeshVisualizationMode;
		OnPilotCameraToggled = InArgs._OnPilotCameraToggled;
		OnMeshVisualizationModeChanged = InArgs._OnMeshVisualizationModeChanged;
		OnFilterChanged = InArgs._OnFilterChanged;
		OnCompositeActorAdded = InArgs._OnCompositeActorAdded;
		OnLayerAdded = InArgs._OnLayerAdded;
		OnFillAddPassMenu = InArgs._OnFillAddPassMenu;

		InitializeFilters();
		
		ChildSlot
		[
			SNew(SVerticalBox)

			+SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)

				+SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SPositiveActionButton)
					.Icon(FAppStyle::Get().GetBrush("Icons.Plus"))
					.Text(LOCTEXT("AddMediaButtonLabel", "Add"))
					.ToolTipText(LOCTEXT("AddMediaButtonToolTip", "Add new composite layer to the selected composite actor"))
					.OnGetMenuContent(this, &SCompositePanelLayerTreeToolbar::GetAddMenuContent)
				]

				+SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.f, 0.f, 4.f, 0.f)
				[
					SNew(SCheckBox)
					.Padding(FMargin(8.0f, 8.0f))
					.Style(&FAppStyle::Get().GetWidgetStyle<FToolBarStyle>("ViewportToolbar.Raised").ToggleButton)
					.Type(ESlateCheckBoxType::ToggleButton)
					.ToolTipText(LOCTEXT("PilotButtonToolTip", "Pilot the camera actor associated with the selected composite actor"))
					.IsEnabled(InArgs._CanPilotCamera)
					.IsChecked_Lambda([this]
					{
						return IsPilotingCamera.Get(false) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
					})
					.OnCheckStateChanged_Lambda([this](ECheckBoxState CheckState)
					{
						OnPilotCameraToggled.ExecuteIfBound(CheckState == ECheckBoxState::Checked);
					})
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush("LevelViewport.PilotSelectedActor"))
						.ColorAndOpacity(FSlateColor::UseForeground())
					]
				]

				+SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0.f, 0.f, 4.f, 0.f)
				[
					SNew(SCompositeMeshVisualizationToolBarButton)
					.ToolTipText(LOCTEXT("MeshVisualizationButtonToolTip",
						"Composite mesh visualization mode.\n\n"
						"Drives the scalar parameter \"MeshVisualization\" on the material parameter collection MPC_Composite (0 = off, 1 = on).\n\n"
						"The default plugin composite-mesh materials sample this parameter to overlay a debug UV grid. "
						"Custom materials can opt in by sampling the same parameter on MPC_Composite and using the "
						"MF_CompositeMeshVizGrid material function to generate the grid mask."))
					.IconBrush(FCompositeEditorStyle::Get().GetBrush("CompositeEditor.CompositeMeshVisualization"))
					.IconColor_Lambda([this]() -> FSlateColor
					{
						return MeshVisualizationMode.Get(ECompositeMeshVisualizationMode::Disabled) != ECompositeMeshVisualizationMode::Disabled
							? FSlateColor(FStyleColors::AccentBlue)
							: FSlateColor::UseForeground();
					})
					.OnGetMenuContent(this, &SCompositePanelLayerTreeToolbar::GetMeshVisualizationMenuContent)
				]

				+SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0.f, 0.f, 4.f, 0.f)
				[
					UE::MediaProfile::Menus::CreateMediaProfileToolBarButton(LOCTEXT("MediaProfileToolBarButtonTooltip", "Open or select a media profile"))
				]
				
				+SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SAssignNew(SearchBox, SFilterSearchBox)
					.HintText(LOCTEXT("FilterSearch", "Search..."))
					.ToolTipText(LOCTEXT("FilterSearchHint", "Type here to search for specific composite layers"))
					.OnTextChanged_Lambda([this](const FText& InText)
					{
						TextFilter->SetRawFilterText(InText);
					})
				]

				+SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.f, 0.f, 0.f, 0.f)
				[
					SNew(SComboButton)
					.ComboButtonStyle(FAppStyle::Get(), "SimpleComboButtonWithIcon")
					.HasDownArrow(false)
					.ButtonContent()
					[
						SNew(SImage)
						.ColorAndOpacity(FSlateColor::UseForeground())
						.Image(FAppStyle::Get().GetBrush("Icons.Settings"))
					]
				]
			]
		];
	}

	/** Gets whether the specified tree item passes any filters enabled in the toolbar */
	bool ItemPassesFilters(const FFilterType& InItem) const
	{
		return TextFilter->PassesFilter(InItem);
	}

	/** Clears the toolbar filters, along with the text shown in the search box */
	void ClearFilter()
	{
		if (SearchBox.IsValid())
		{
			SearchBox->SetText(FText::GetEmpty());
		}
		TextFilter->SetRawFilterText(FText::GetEmpty());
	}
	
private:
	/** Configures any filters for the toolbar */
	void InitializeFilters()
	{
		TextFilter = MakeShared<FCompositeLayersFilter>(FCompositeLayersFilter::FItemToStringArray::CreateLambda([](const FFilterType& InItem, TArray<FString>& OutStrings)
		{
			if (!InItem.IsValid())
			{
				return;
			}

			if (!InItem->HasValidCompositeActor())
			{
				return;
			}

			OutStrings.Add(InItem->CompositeActor->GetActorNameOrLabel());
			OutStrings.Add(InItem->CompositeActor->GetClass()->GetDisplayNameText().ToString());

			if (UCompositeLayerBase* CompositeLayer = InItem->GetCompositeLayer())
			{
				OutStrings.Add(CompositeLayer->GetDisplayName());
				OutStrings.Add(CompositeLayer->GetClass()->GetDisplayNameText().ToString());
			}

			if (UCompositePassBase* CompositePass = InItem->GetCompositePass())
			{
				OutStrings.Add(CompositePass->GetDisplayName().IsEmpty() ? CompositePass->GetName() : CompositePass->GetDisplayName());
				OutStrings.Add(CompositePass->GetClass()->GetDisplayNameText().ToString());
			}
		}));
		
		TextFilter->OnChanged().AddSP(this, &SCompositePanelLayerTreeToolbar::FilterChanged);
	}

	/** Gets the menu content of the Add button, which will allow users to pick which kind of layer they want to add */
	TSharedRef<SWidget> GetAddMenuContent()
	{
		constexpr bool bCloseMenuAfterSelection = true;
		FMenuBuilder MenuBuilder(bCloseMenuAfterSelection, nullptr);

		MenuBuilder.BeginSection("Actor", LOCTEXT("AddActorSectionLabel", "Actor"));
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("PlaceCompositeActorLabel", "Place Composite Actor"),
				LOCTEXT("PlaceCompositeActorToolTip", "Add a new Composite Actor to the level"),
				FSlateIconFinder::FindIconForClass(ACompositeActor::StaticClass()),
				FUIAction(FExecuteAction::CreateSP(this, &SCompositePanelLayerTreeToolbar::AddActor)));
		}
		MenuBuilder.EndSection();

		MenuBuilder.BeginSection("Actor", LOCTEXT("AddLayerSectionLabel", "Layer"));
		
		// Menu actions can outlive the toolbar, so they hold it weakly
		TWeakPtr<SCompositePanelLayerTreeToolbar> WeakToolbar = StaticCastSharedRef<SCompositePanelLayerTreeToolbar>(AsShared());
		CompositePanelLayerTree::FillAddLayerTypeEntries(MenuBuilder,
			[WeakToolbar](const UClass* InLayerType)
			{
				if (TSharedPtr<SCompositePanelLayerTreeToolbar> Toolbar = WeakToolbar.Pin()) { Toolbar->AddLayer(InLayerType); }
			},
			[WeakToolbar]
			{
				TSharedPtr<SCompositePanelLayerTreeToolbar> Toolbar = WeakToolbar.Pin();
				return Toolbar.IsValid() && Toolbar->CanAddLayer.Get(true);
			});

		MenuBuilder.EndSection();

		if (CanAddPass.Get(false))
		{
			// The tree opens its own sections: the pass list, then a plate's Add Passes To Plate Layer choice
			OnFillAddPassMenu.ExecuteIfBound(MenuBuilder);
		}
		else
		{
			MenuBuilder.BeginSection("Pass", LOCTEXT("AddPassSectionLabel", "Pass"));
			MenuBuilder.AddMenuEntry(
				LOCTEXT("SelectLayerToAddPassLabel", "Select a Layer to add a Pass"),
				LOCTEXT("SelectLayerToAddPassToolTip", "Select a layer in the tree to choose a pass to add to it."),
				FSlateIcon(),
				FUIAction(FExecuteAction(), FCanExecuteAction::CreateLambda([]
				{
					return false;
				})));
			MenuBuilder.EndSection();
		}

		return MenuBuilder.MakeWidget();
	}

	/** Builds the composite mesh visualization radio menu. */
	TSharedRef<SWidget> GetMeshVisualizationMenuContent()
	{
		constexpr bool bCloseMenuAfterSelection = true;
		FMenuBuilder MenuBuilder(bCloseMenuAfterSelection, nullptr);

		MenuBuilder.BeginSection("CompositeMeshVisualization", LOCTEXT("MeshVisualizationSectionLabel", "Composite Mesh Visualization"));
		{
			auto MakeEntry = [this, &MenuBuilder](ECompositeMeshVisualizationMode InMode, const FText& Label, const FText& ToolTip)
			{
				MenuBuilder.AddMenuEntry(
					Label,
					ToolTip,
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateLambda([this, InMode]
						{
							OnMeshVisualizationModeChanged.ExecuteIfBound(InMode);
						}),
						FCanExecuteAction(),
						FIsActionChecked::CreateLambda([this, InMode]
						{
							return MeshVisualizationMode.Get(ECompositeMeshVisualizationMode::Disabled) == InMode;
						})),
					NAME_None,
					EUserInterfaceActionType::RadioButton);
			};

			MakeEntry(
				ECompositeMeshVisualizationMode::Disabled,
				LOCTEXT("MeshVisualizationDisabled", "Disable Visualization"),
				LOCTEXT("MeshVisualizationDisabledToolTip", "Composite mesh visualization is off."));

			MakeEntry(
				ECompositeMeshVisualizationMode::EnabledWhenNotPiloting,
				LOCTEXT("MeshVisualizationEnabledWhenNotPiloting", "Visualize When Not Piloting"),
				LOCTEXT("MeshVisualizationEnabledWhenNotPilotingToolTip", "Show the composite mesh debug grid only when the active composite actor's camera is not being piloted."));

			MakeEntry(
				ECompositeMeshVisualizationMode::Enabled,
				LOCTEXT("MeshVisualizationEnabled", "Always Visualize"),
				LOCTEXT("MeshVisualizationEnabledToolTip", "Always show the composite mesh debug grid."));
		}
		MenuBuilder.EndSection();

		return MenuBuilder.MakeWidget();
	}

	/** Callback raised when 'Place Composite Actor' is selected in the Add dropdown menu */
	void AddActor()
	{
		OnCompositeActorAdded.ExecuteIfBound();
	}
	
	/** Callback raised when a layer type is selected in the Add dropdown menu */
	void AddLayer(const UClass* InLayerType)
	{
		OnLayerAdded.ExecuteIfBound(InLayerType);
	}

	/** Callback raised when the toolbar's active filter has changed */
	void FilterChanged()
	{
		OnFilterChanged.ExecuteIfBound();
	}
	
private:
	/** Attribute used to query if a camera actor is actively being piloted in the editor */
	TAttribute<bool> IsPilotingCamera;

	/** Gets whether there is a valid composite actor that a layer can be added to */
	TAttribute<bool> CanAddLayer;

	/** Gets whether there is a valid composite layer that a pass can be added to */
	TAttribute<bool> CanAddPass;

	/** Attribute used to query the current composite mesh visualization mode from the editor settings */
	TAttribute<ECompositeMeshVisualizationMode> MeshVisualizationMode;

	/** Manages the text filter that has been entered into the filter text box */
	TSharedPtr<FCompositeLayersFilter> TextFilter;

	/** The search box whose text drives TextFilter */
	TSharedPtr<SFilterSearchBox> SearchBox;

	FOnPilotCameraToggled OnPilotCameraToggled;
	FOnMeshVisualizationModeChanged OnMeshVisualizationModeChanged;
	FSimpleDelegate OnFilterChanged;
	FSimpleDelegate OnCompositeActorAdded;
	FOnLayerAdded OnLayerAdded;
	FOnFillAddPassMenu OnFillAddPassMenu;
};

/** Uses Slate's disabled styling during painting while keeping row content enabled for input. */
class SCompositeRowContent : public SBorder
{
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		return SBorder::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle,
			bParentEnabled && !GetShowDisabledEffect());
	}
};

/** Row widget used to display a tree item in the composite layer tree */
class SCompositePanelLayerTreeItemRow : public SMultiColumnTableRow<SCompositePanelLayerTree::FCompositeActorTreeItemPtr>
{
	using FTreeItem = SCompositePanelLayerTree::FCompositeActorTreeItem;
	using FTreeItemPtr = SCompositePanelLayerTree::FCompositeActorTreeItemPtr;
	using FTreeItemWeakPtr = TWeakPtr<FTreeItem>;
	static constexpr float TreeIndentAmount = 12.0f;
	
public:
	DECLARE_DELEGATE_OneParam(FOnCompositeActorActivated, const TStrongObjectPtr<ACompositeActor>&)
	DECLARE_DELEGATE_RetVal_OneParam(FReply, FOnLayerSoloToggled, const FTreeItemPtr&)
	DECLARE_DELEGATE_TwoParams(FOnLayerMoved, const FTreeItemPtr& /* InItemToMove */, int32 /* InDestIndex */)
	DECLARE_DELEGATE_ThreeParams(FOnPassesMoved, const TArray<FTreeItemPtr>& /* InItemsToMove */, const FTreeItemPtr& /* InTargetItem */, int32 /* InDestIndex */)
	DECLARE_DELEGATE_OneParam(FOnRowPressed, const FTreeItemPtr& /* InPressedItem */)

private:
	/** Drag/drop operation for changing the order of sources or outputs in the tree view */
	class FCompositeLayerDragDropOp : public FDecoratedDragDropOp
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FCompositeLayerDragDropOp, FDecoratedDragDropOp)

		/** InDraggedPassItems are every pass row being dragged, including InDraggedItem; empty for layer drags */
		static TSharedRef<FCompositeLayerDragDropOp> New(const FTreeItemPtr& InDraggedItem, const TArray<FTreeItemPtr>& InDraggedPassItems = {})
		{
			TSharedRef<FCompositeLayerDragDropOp> Operation = MakeShared<FCompositeLayerDragDropOp>();
			Operation->DraggedItem = InDraggedItem;
			for (const FTreeItemPtr& PassItem : InDraggedPassItems)
			{
				Operation->DraggedPassItems.Add(PassItem);
			}
			Operation->Construct();
			return Operation;
		}

		virtual void Construct() override
		{
			if (FTreeItemPtr PinnedItem = DraggedItem.Pin())
			{
				if (PinnedItem->IsPassItem() && DraggedPassItems.Num() > 1)
				{
					const UCompositePassBase* CompositePass = PinnedItem->GetCompositePass();
					const FSlateBrush* PassIcon = CompositePass ? FSlateIconFinder::FindIconForClass(CompositePass->GetClass()).GetIcon() : nullptr;
					SetToolTip(FText::Format(LOCTEXT("DragMultiplePassesToolTip", "{0} passes"), DraggedPassItems.Num()), PassIcon);
				}
				else if (PinnedItem->IsPassItem())
				{
					if (UCompositePassBase* CompositePass = PinnedItem->GetCompositePass())
					{
						const FString PassName = !CompositePass->GetDisplayName().IsEmpty() ? CompositePass->GetDisplayName() : CompositePass->GetName();
						const FSlateBrush* PassIcon = FSlateIconFinder::FindIconForClass(CompositePass->GetClass()).GetIcon();
						SetToolTip(FText::FromString(PassName), PassIcon);
					}
				}
				else if (UCompositeLayerBase* CompositeLayer = PinnedItem->GetCompositeLayer())
				{
					const FString LayerName = !CompositeLayer->GetDisplayName().IsEmpty() ? CompositeLayer->GetDisplayName() : CompositeLayer->GetName();
					const FSlateBrush* LayerIcon = FSlateIconFinder::FindIconForClass(CompositeLayer->GetClass()).GetIcon();
					SetToolTip(FText::FromString(LayerName), LayerIcon);
				}
			}

			// Capture the tooltip as the default so per-target feedback set during the drag can be reset
			SetupDefaults();

			FDecoratedDragDropOp::Construct();
		}

		/** Resolves the dragged pass rows that are still valid */
		TArray<FTreeItemPtr> GetDraggedPassItems() const
		{
			TArray<FTreeItemPtr> Items;
			for (const FTreeItemWeakPtr& WeakItem : DraggedPassItems)
			{
				if (FTreeItemPtr Item = WeakItem.Pin(); Item.IsValid() && Item->GetCompositePass())
				{
					Items.Add(Item);
				}
			}
			return Items;
		}

		FTreeItemWeakPtr DraggedItem;

		/** Every pass row being dragged, including DraggedItem when it is a pass */
		TArray<FTreeItemWeakPtr> DraggedPassItems;
	};
	
public:
	SLATE_BEGIN_ARGS(SCompositePanelLayerTreeItemRow) { }
		SLATE_EVENT(FOnCompositeActorActivated, OnCompositeActorActivated)
		SLATE_EVENT(FOnLayerSoloToggled, OnLayerSoloToggled)
		SLATE_EVENT(FOnLayerMoved, OnLayerMoved)
		SLATE_EVENT(FOnPassesMoved, OnPassesMoved)
		SLATE_EVENT(FOnRowPressed, OnRowPressed)
		SLATE_EVENT(FSimpleDelegate, OnItemRenamed)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTable, FTreeItemPtr InTreeItem)
	{
		TreeItem = InTreeItem;
		OnCompositeActorActivated = InArgs._OnCompositeActorActivated;
		OnLayerSoloToggled = InArgs._OnLayerSoloToggled;
		OnLayerMoved = InArgs._OnLayerMoved;
		OnPassesMoved = InArgs._OnPassesMoved;
		OnRowPressed = InArgs._OnRowPressed;
		OnItemRenamed = InArgs._OnItemRenamed;

		STableRow<FTreeItemPtr>::FArguments Args = FSuperRowType::FArguments()
           .Style(&FAppStyle::Get().GetWidgetStyle<FTableRowStyle>("SceneOutliner.TableViewRow"))
           .OnDragDetected(this, &SCompositePanelLayerTreeItemRow::HandleDragDetected)
           .OnCanAcceptDrop(this, &SCompositePanelLayerTreeItemRow::HandleCanAcceptDrop)
           .OnAcceptDrop(this, &SCompositePanelLayerTreeItemRow::HandleAcceptDrop);
		
		SMultiColumnTableRow::Construct(Args, InOwnerTable);

		if (TreeItem->IsPassListHeaderItem())
		{
			if (const FProperty* PassListProperty = TreeItem->GetPassListProperty())
			{
				SetToolTipText(PassListProperty->GetToolTipText());
			}
		}
	}

	/** Sets the name text block to be in edit mode for this row widget */
	void RequestRename()
	{
		if (NameTextBlock.IsValid())
		{
			NameTextBlock->EnterEditingMode();
		}
	}
	
private:
	/** A 1px line, centred in the header row's height */
	static TSharedRef<SWidget> MakeSeparatorLine()
	{
		return SNew(SBox)
			.HeightOverride(CompositePanelLayerTree::PassListHeaderRowHeight)
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.HeightOverride(1.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("WhiteBrush"))
					.ColorAndOpacity(FStyleColors::InputOutline)
				]
			];
	}

	/**
	 * Pass list header rows are a line across the whole row, broken in the name column by the list's label in the menu heading style.
	 * The label lines up with the pass names below it.
	 */
	TSharedRef<SWidget> GenerateSeparatorWidgetForColumn(const FName& InColumnName)
	{
		if (InColumnName != CompositePanelLayerTree::LayerTreeColumn_Name)
		{
			return MakeSeparatorLine();
		}

		const bool bMediaHeader = TreeItem->IsMediaSeparatorItem();
		const FText Label = bMediaHeader
			? LOCTEXT("MediaPassesHeader", "Media Passes")
			: LOCTEXT("LayerPassesHeader", "Layer Passes");

		// Same spacing as a pass row's name column: indent, then the 16px icon slot and its 6px gap, then the label
		constexpr float IconSlotWidth = 16.0f + 6.0f;
		constexpr float LabelGap = 4.0f;
		return SNew(SHorizontalBox)

			+SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SOverlay)
				+SOverlay::Slot()
				[
					MakeSeparatorLine()
				]
				+SOverlay::Slot()
				.VAlign(VAlign_Center)
				.Padding(6.f, 0.f, 0.f, 0.f)
				[
					SNew(SExpanderArrow, SharedThis(this)).IndentAmount(TreeIndentAmount)
				]
			]

			+SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.f, 0.f, LabelGap, 0.f)
			[
				SNew(SBox)
				.WidthOverride(IconSlotWidth - LabelGap)
				[
					MakeSeparatorLine()
				]
			]

			+SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Label.ToUpper())
				.TextStyle(FAppStyle::Get(), "Menu.Heading")
			]

			+SHorizontalBox::Slot()
			.Padding(LabelGap, 0.f, 0.f, 0.f)
			[
				MakeSeparatorLine()
			];
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& InColumnName) override
	{
		return SNew(SCompositeRowContent)
			.BorderImage(FAppStyle::GetBrush("NoBorder"))
			.Padding(0.0f)
			.ShowEffectWhenDisabled_Lambda([this]
			{
				const TStrongObjectPtr<ACompositeActor> CompositeActor = TreeItem->CompositeActor.Pin();
				const bool bActorInactive = CompositeActor && (!CompositeActor->GetIsEnabled() || !CompositeActor->GetIsActive());
				const UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer();
				const bool bLayerDisabled = CompositeLayer && !CompositeLayer->GetIsEnabled();
				return bActorInactive || bLayerDisabled;
			})
			[
				GenerateColumnContent(InColumnName)
			];
	}

	TSharedRef<SWidget> GenerateColumnContent(const FName& InColumnName)
	{
		if (TreeItem->IsPassListHeaderItem())
		{
			return GenerateSeparatorWidgetForColumn(InColumnName);
		}

		// Padding for column contents for the first column is the base value of 3.5 (based on SHeaderRow)
		// Subsequent columns need to account for the splitter size (which is default 1.0f)
		constexpr float FirstColumnHorizontalPadding = 3.5f;
		constexpr float SplitterSize = 1.0f;
		constexpr float ColumnHorizontalPadding = FirstColumnHorizontalPadding + SplitterSize;

		if (InColumnName == CompositePanelLayerTree::LayerTreeColumn_Active)
		{
			return SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("NoBorder"))
				.Padding(FirstColumnHorizontalPadding, 0.0f)
				[
					SNew(SCheckBox)
						.Style(FAppStyle::Get(), "RadioButton")
						.ToolTipText(LOCTEXT("ItemActiveTooltip", "Activate this composite actor (only one can be active at a time)"))
						.Visibility(this, &SCompositePanelLayerTreeItemRow::IsItemActiveVisible)
						.IsChecked(this, &SCompositePanelLayerTreeItemRow::IsItemActive)
						.IsEnabled(this, &SCompositePanelLayerTreeItemRow::IsItemActiveEnabled)
						.OnCheckStateChanged(this, &SCompositePanelLayerTreeItemRow::OnIsItemActiveChanged)
				];
		}
		else if (InColumnName == CompositePanelLayerTree::LayerTreeColumn_Enabled)
		{
			return SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("NoBorder"))
				.Padding(ColumnHorizontalPadding, 0.f)
				[
					SNew(SCheckBox)
						.ToolTipText(LOCTEXT("ItemEnabledTooltip", "Enable this actor, layer, or pass"))
						.IsChecked(this, &SCompositePanelLayerTreeItemRow::IsItemEnabled)
						.OnCheckStateChanged(this, &SCompositePanelLayerTreeItemRow::OnIsItemEnabledChanged)
				];
		}
		else if (InColumnName == CompositePanelLayerTree::LayerTreeColumn_Solo)
		{
			return SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("NoBorder"))
				.Padding(ColumnHorizontalPadding, 0.f)
				[
					SAssignNew(SoloButtonImage, SImage).Image(FAppStyle::GetBrush("MediaAsset.AssetActions.Solo.Small"))
					.ToolTipText(LOCTEXT("ItemSoloTooltip", "Solo this layer (hides all others)"))
					.ColorAndOpacity_Raw(this, &SCompositePanelLayerTreeItemRow::GetItemSoloIconColor)
					.OnMouseButtonDown(this, &SCompositePanelLayerTreeItemRow::OnItemSoloIconMouseButtonDown)
				];
		}
		else if (InColumnName == CompositePanelLayerTree::LayerTreeColumn_Name)
		{
			return SNew(SHorizontalBox)

				+SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(6.f, 0.f, 0.f, 0.f)
				[
					SNew(SExpanderArrow, SharedThis(this)).IndentAmount(TreeIndentAmount)
				]
				
				+SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 1.0f, 6.0f, 1.0f)
				[
					SNew(SBox)
					.WidthOverride(16.0f)
					.HeightOverride(16.0f)
					[
						SNew(SImage).Image(this, &SCompositePanelLayerTreeItemRow::GetItemIcon)
					]
				]

				+SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				[
					SAssignNew(NameTextBlock, SInlineEditableTextBlock)
					.Text(this, &SCompositePanelLayerTreeItemRow::GetItemName)
					.ToolTipText(this, &SCompositePanelLayerTreeItemRow::GetItemToolTip)
					.OnTextCommitted(this, &SCompositePanelLayerTreeItemRow::OnItemNameChanged)
					.IsSelected(FIsSelected::CreateSP(this, &SCompositePanelLayerTreeItemRow::IsSelectedExclusively))
				];
		}
		else if (InColumnName == CompositePanelLayerTree::LayerTreeColumn_Type)
		{
			return SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("NoBorder"))
				.Padding(ColumnHorizontalPadding, 0.f)
				[
					SNew(STextBlock)
					.Text(this, &SCompositePanelLayerTreeItemRow::GetItemType)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				];
		}
		else if (InColumnName == CompositePanelLayerTree::LayerTreeColumn_Operation)
		{
			return SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("NoBorder"))
				.Padding(ColumnHorizontalPadding, 0.f)
				[
					SNew(STextBlock)
					.Text(this, &SCompositePanelLayerTreeItemRow::GetItemOperation)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				];
		}
		
		return SNullWidget::NullWidget;
	}

	/** Gets the composite actor of an actor row. Layer and pass rows, including stale ones, never act on their actor. */
	TStrongObjectPtr<ACompositeActor> GetCompositeActor() const
	{
		return TreeItem->IsActorItem() && TreeItem->HasValidCompositeActor() ? TreeItem->CompositeActor.Pin() : nullptr;
	}

	/** Gets the visibility state for the row item's Active flag */
	EVisibility IsItemActiveVisible() const
	{
		// Only display active toggles on composite actor rows
		const bool bIsVisible = TreeItem->HasValidCompositeActor() && !TreeItem->HasValidCompositeLayer();

		return bIsVisible ? EVisibility::Visible : EVisibility::Hidden;
	}

	/** Gets the checkbox state for the row item's Active flag */
	ECheckBoxState IsItemActive() const
	{
		if (TStrongObjectPtr<ACompositeActor> CompositeActor = GetCompositeActor())
		{
			return CompositeActor->GetIsActive() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		}

		return ECheckBoxState::Unchecked;
	}

	/** Gets the checkbox enabled state for the row item's Active flag */
	bool IsItemActiveEnabled() const
	{
		if (TStrongObjectPtr<ACompositeActor> CompositeActor = GetCompositeActor())
		{
			return CompositeActor->IsInVPRole();
		}

		return true;
	}

	/** Raised when the row item's Active radiobox has changed state */
	void OnIsItemActiveChanged(ECheckBoxState InCheckBoxState)
	{
		if (TStrongObjectPtr<ACompositeActor> CompositeActor = GetCompositeActor())
		{
			const bool bIsActive = (InCheckBoxState == ECheckBoxState::Checked);
			// No transactions, the property is non-transactional
			CompositeActor->SetIsActive(bIsActive);
			OnCompositeActorActivated.ExecuteIfBound(bIsActive ? CompositeActor : nullptr);
		}
	}

	/** Gets the checkbox state for the row item's Enabled flag */
	ECheckBoxState IsItemEnabled() const
	{
		if (TreeItem->IsPassItem())
		{
			if (UCompositePassBase* CompositePass = TreeItem->GetCompositePass())
			{
				return CompositePass->GetIsEnabled() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			}

			// In the case where there is a valid pass index, but the pass itself is null
			return ECheckBoxState::Unchecked;
		}

		if (TreeItem->HasValidCompositeLayer())
		{
			if (UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer())
			{
				return CompositeLayer->GetIsEnabled() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			}
			
			// In the case where there is a valid layer index, but the layer itself is null
			return ECheckBoxState::Unchecked;
		}

		if (TStrongObjectPtr<ACompositeActor> CompositeActor = GetCompositeActor())
		{
			return CompositeActor->GetIsEnabled() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		}
		
		return ECheckBoxState::Unchecked;
	}

	/** Raised when the row item's Enabled checkbox has changed state */
	void OnIsItemEnabledChanged(ECheckBoxState InCheckBoxState)
	{
		if (TreeItem->IsPassItem())
		{
			if (UCompositePassBase* CompositePass = TreeItem->GetCompositePass())
			{
				FScopedTransaction SetEnabledTransaction(LOCTEXT("SetEnabledTransaction", "Set Enabled"));
				CompositePass->Modify();

				CompositePass->SetIsEnabled(InCheckBoxState == ECheckBoxState::Checked);
			}

			return;
		}

		if (TreeItem->HasValidCompositeLayer())
		{
			if (UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer())
			{
				FScopedTransaction SetEnabledTransaction(LOCTEXT("SetEnabledTransaction", "Set Enabled"));
				CompositeLayer->Modify();

				CompositeLayer->SetIsEnabled(InCheckBoxState == ECheckBoxState::Checked);
				return;
			}

			// In the case where there is a valid layer index, but the layer itself is null
			return;
		}

		if (TStrongObjectPtr<ACompositeActor> CompositeActor = GetCompositeActor())
		{
			FScopedTransaction SetEnabledTransaction(LOCTEXT("SetEnabledTransaction", "Set Enabled"));
			CompositeActor->Modify();

			CompositeActor->SetIsEnabled(InCheckBoxState == ECheckBoxState::Checked);
			return;
		}
	}

	/** Gets the color for the row item's Solo icon */
	FSlateColor GetItemSoloIconColor() const
	{
		// Solo only applies to layer rows; GetCompositeLayer() resolves the owning layer for pass rows, so guard explicitly
		if (TreeItem->IsPassItem())
		{
			return FLinearColor::Transparent;
		}

		bool bIsLayer = false;
		bool bIsLayerSolo = false;
		if (UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer())
		{
			bIsLayer = true;
			bIsLayerSolo = CompositeLayer->bIsSolo;
		}
		
		if (!bIsLayer)
		{
			return FLinearColor::Transparent;
		}

		if (SoloButtonImage->IsHovered())
		{
			return FStyleColors::ForegroundHover;
		}

		return (bIsLayerSolo || IsHovered()) ? FSlateColor::UseForeground() : FLinearColor::Transparent;
	}

	/** Raised when the Solo button has been pressed */
	FReply OnItemSoloIconMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& PointerEvent)
	{
		if (PointerEvent.GetEffectingButton() != EKeys::LeftMouseButton)
		{
			return FReply::Unhandled();
		}

		if (OnLayerSoloToggled.IsBound())
		{
			return OnLayerSoloToggled.Execute(TreeItem);
		}

		return FReply::Unhandled();
	}

	/** Gets the visibility of the row item's Solo button */
	EVisibility GetItemSoloVisibility() const
	{
		// Solo only applies to layer rows
		if (TreeItem->IsPassItem())
		{
			return EVisibility::Hidden;
		}

		bool bIsLayerSolo = false;
		if (UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer())
		{
			bIsLayerSolo = CompositeLayer->bIsSolo;
		}
		
		return (IsHighlighted() || bIsLayerSolo) ? EVisibility::Visible : EVisibility::Hidden;
	}

	/** Gets the row item's icon to display next to its name */
	const FSlateBrush* GetItemIcon() const
	{
		if (TreeItem->IsPassItem())
		{
			if (UCompositePassBase* CompositePass = TreeItem->GetCompositePass())
			{
				return FSlateIconFinder::FindIconForClass(CompositePass->GetClass()).GetIcon();
			}

			// In the case where there is a valid pass index, but the pass itself is null
			return nullptr;
		}

		if (TreeItem->HasValidCompositeLayer())
		{
			if (UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer())
			{
				return FSlateIconFinder::FindIconForClass(CompositeLayer->GetClass()).GetIcon();
			}
			
			// In the case where there is a valid layer index, but the layer itself is null
			return nullptr;
		}
		
		if (TStrongObjectPtr<ACompositeActor> CompositeActor = GetCompositeActor())
		{
			return FSlateIconFinder::FindIconForClass(CompositeActor->GetClass()).GetIcon(); 
		}

		return nullptr;
	}

	/** Gets the row item's display name */
	FText GetItemName() const
	{
		if (TreeItem->IsPassItem())
		{
			if (UCompositePassBase* CompositePass = TreeItem->GetCompositePass())
			{
				if (CompositePass->GetDisplayName().IsEmpty())
				{
					// Display the UObject name for the pass if its display name is empty.
					return FText::FromString(CompositePass->GetName());
				}

				return FText::FromString(CompositePass->GetDisplayName());
			}

			// In the case where there is a valid pass index, but the pass itself is null
			return LOCTEXT("PassNotConfiguredLabel", "Pass not configured");
		}

		if (TreeItem->HasValidCompositeLayer())
		{
			if (UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer())
			{
				if (CompositeLayer->GetDisplayName().IsEmpty())
				{
					// Display the UObject name for the layer if its display name is empty.
					return FText::FromString(CompositeLayer->GetName());
				}
			
				return FText::FromString(CompositeLayer->GetDisplayName());
			}

			// In the case where there is a valid layer index, but the layer itself is null
			return LOCTEXT("LayerNotConfiguredLabel", "Layer not configured");
		}

		if (TStrongObjectPtr<ACompositeActor> CompositeActor = GetCompositeActor())
		{
			return FText::FromString(CompositeActor->GetActorNameOrLabel());
		}

		return FText::GetEmpty();
	}

	/** Raised when the row item's name has been changed */
	void OnItemNameChanged(const FText& InNewName, ETextCommit::Type InCommitType)
	{
		if (TreeItem->IsPassItem())
		{
			if (UCompositePassBase* CompositePass = TreeItem->GetCompositePass())
			{
				FScopedTransaction SetPassNameTransaction(LOCTEXT("SetPassNameTransaction", "Set Pass Name"));
				CompositePass->Modify();

				CompositePass->SetDisplayName(InNewName.ToString());
				OnItemRenamed.ExecuteIfBound();
			}

			return;
		}

		if (TreeItem->HasValidCompositeLayer())
		{
			if (UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer())
			{
				FScopedTransaction SetLayerNameTransaction(LOCTEXT("SetLayerNameTransaction", "Set Layer Name"));
				CompositeLayer->Modify();

				CompositeLayer->SetDisplayName(InNewName.ToString());
				OnItemRenamed.ExecuteIfBound();
				return;
			}

			// In the case where there is a valid layer index, but the layer itself is null
			return;
		}

		if (TStrongObjectPtr<ACompositeActor> CompositeActor = GetCompositeActor())
		{
			FScopedTransaction RenameActorTransaction(LOCTEXT("RenameActorTransaction", "Rename Composite Actor"));
			FActorLabelUtilities::RenameExistingActor(CompositeActor.Get(), InNewName.ToString(), true);
			OnItemRenamed.ExecuteIfBound();
		}
	}

	/** Gets the row item's tooltip, drawn from the pass, layer, or actor class's documentation. */
	FText GetItemToolTip() const
	{
		if (TreeItem.IsValid())
		{
			if (TreeItem->IsPassItem())
			{
				if (const UCompositePassBase* CompositePass = TreeItem->GetCompositePass())
				{
					return CompositePass->GetClass()->GetToolTipText();
				}
			}
			else if (TreeItem->HasValidCompositeLayer())
			{
				if (const UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer())
				{
					return CompositeLayer->GetClass()->GetToolTipText();
				}
			}
			else if (TStrongObjectPtr<ACompositeActor> CompositeActor = GetCompositeActor())
			{
				return CompositeActor->GetClass()->GetToolTipText();
			}
		}

		return FText::GetEmpty();
	}

	/** Gets the display text of the row item's type */
	FText GetItemType() const
	{
		if (TreeItem->IsPassItem())
		{
			if (UCompositePassBase* CompositePass = TreeItem->GetCompositePass())
			{
				return CompositePass->GetClass()->GetDisplayNameText();
			}

			return LOCTEXT("NoneTypeLabel", "None");
		}

		if (TreeItem->HasValidCompositeLayer())
		{
			if (UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer())
			{
				return CompositeLayer->GetClass()->GetDisplayNameText();
			}

			return LOCTEXT("NoneTypeLabel", "None");
		}

		if (TStrongObjectPtr<ACompositeActor> CompositeActor = GetCompositeActor())
		{
			return CompositeActor->GetClass()->GetDisplayNameText();
		}

		return FText::GetEmpty();
	}

	/** Gets the display text of the row item's compositing operation */
	FText GetItemOperation() const
	{
		// Operations only apply to layer rows; GetCompositeLayer() resolves the owning layer for pass rows, so guard explicitly
		if (!TreeItem->IsPassItem())
		{
			if (UCompositeLayerBase* CompositeLayer = TreeItem->GetCompositeLayer())
			{
				return StaticEnum<ECompositeCoreMergeOp>()->GetDisplayNameTextByValue((int64)CompositeLayer->Operation);
			}
		}

		return LOCTEXT("NullOperationLabel", "-");
	}

	/** Raised when a drag start has been detected on this row item */
	FReply HandleDragDetected(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
	{
		if (!TreeItem.IsValid())
		{
			return FReply::Unhandled();
		}

		if (!TreeItem->HasValidCompositeLayer() || TreeItem->IsPassListHeaderItem())
		{
			return FReply::Unhandled();
		}

		if (MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
		{
			// A pass drag carries every selected pass row when the grabbed row is part of the selection
			TArray<FTreeItemPtr> DraggedPassItems;
			if (TreeItem->IsPassItem())
			{
				TSharedPtr<ITypedTableView<FTreeItemPtr>> OwnerTable = OwnerTablePtr.Pin();
				if (OwnerTable.IsValid() && OwnerTable->Private_IsItemSelected(TreeItem))
				{
					for (const FTreeItemPtr& SelectedItem : OwnerTable->GetSelectedItems())
					{
						if (SelectedItem.IsValid() && SelectedItem->IsPassItem() && SelectedItem->GetCompositePass())
						{
							DraggedPassItems.Add(SelectedItem);
						}
					}
				}

				if (!DraggedPassItems.Contains(TreeItem))
				{
					DraggedPassItems.Reset();
					DraggedPassItems.Add(TreeItem);
				}
			}

			TSharedPtr<FDragDropOperation> DragDropOp = FCompositeLayerDragDropOp::New(TreeItem, DraggedPassItems);
			return FReply::Handled().BeginDragDrop(DragDropOp.ToSharedRef());
		}

		return FReply::Unhandled();
	}

	/** Raised when the user is attempting to drop something onto this item */
	TOptional<EItemDropZone> HandleCanAcceptDrop(const FDragDropEvent& InDragDropEvent, EItemDropZone InItemDropZone, FTreeItemPtr InTreeItem)
	{
		TSharedPtr<FCompositeLayerDragDropOp> DragDropOp = InDragDropEvent.GetOperationAs<FCompositeLayerDragDropOp>();

		if (!DragDropOp.IsValid() || !DragDropOp->DraggedItem.IsValid())
		{
			return TOptional<EItemDropZone>();
		}

		FTreeItemPtr DraggedItem = DragDropOp->DraggedItem.Pin();

		if (DraggedItem->IsPassItem())
		{
			// Passes can be dropped onto any pass or layer row, including layers of other composite actors;
			// passes are instanced subobjects with no actor affinity, and are re-outered on cross-layer moves
			const TArray<FTreeItemPtr> DraggedPassItems = DragDropOp->GetDraggedPassItems();
			UCompositeLayerBase* TargetLayer = InTreeItem.IsValid() ? InTreeItem->GetCompositeLayer() : nullptr;
			if (DraggedPassItems.IsEmpty() || !TargetLayer)
			{
				return TOptional<EItemDropZone>();
			}

			// Validate against the destination list, including plate media-pass restrictions.
			int32 DestIndex = InTreeItem->IsPassItem()
				? (InItemDropZone == EItemDropZone::AboveItem ? InTreeItem->PassIndex : InTreeItem->PassIndex + 1)
				: 0;
			FTreeItemPtr TargetItem = ResolveRowDropTarget(InTreeItem);
			if (InTreeItem->IsPassListHeaderItem())
			{
				TargetItem = SCompositePanelLayerTree::MakeSeparatorDropTarget(InTreeItem, InItemDropZone == EItemDropZone::AboveItem, DestIndex);
			}

			TSharedPtr<ICompositePassListOwner> TargetPassListOwner = TargetItem.IsValid() ? TargetItem->GetPassListOwner() : nullptr;
			// Passes reordered within their own list are already there; only passes from other lists must be accepted
			const bool bCanAddAll = TargetPassListOwner.IsValid() && !DraggedPassItems.ContainsByPredicate(
				[&TargetPassListOwner, &TargetItem, DestIndex](const FTreeItemPtr& Item)
				{
					const bool bSameList = Item->GetCompositeLayer() == TargetItem->GetCompositeLayer() && Item->bMediaPass == TargetItem->bMediaPass;
					return !bSameList && (SCompositePanelLayerTree::IsCrossLayerMoveBlocked(Item->GetCompositePass(), TargetItem->GetCompositeLayer())
						|| !TargetPassListOwner->CanAddPass(Item->GetCompositePass()->GetClass(), INDEX_NONE, DestIndex));
				});
			if (!bCanAddAll)
			{
				DragDropOp->SetToolTip(
					LOCTEXT("CannotDropPassToolTip", "This pass can't be added to the target layer"),
					FAppStyle::GetBrush("Graph.ConnectorFeedback.Error"));
				return TOptional<EItemDropZone>();
			}

			DragDropOp->ResetToDefaultToolTip();

			// Dropping onto a header joins the list below it; above the Media Passes header is the end of the layer passes
			if (InTreeItem->IsPassListHeaderItem())
			{
				return InItemDropZone == EItemDropZone::AboveItem && InTreeItem->IsMediaSeparatorItem() ? EItemDropZone::AboveItem : EItemDropZone::BelowItem;
			}

			// Dropping onto a layer row inserts the pass at the top of that layer's pass list
			if (!InTreeItem->IsPassItem())
			{
				return EItemDropZone::BelowItem;
			}

			return InItemDropZone == EItemDropZone::OntoItem ? EItemDropZone::AboveItem : InItemDropZone;
		}

		// Layer drags can't target pass or separator rows
		if (InTreeItem->IsPassItem() || InTreeItem->IsPassListHeaderItem())
		{
			return TOptional<EItemDropZone>();
		}

		if (DraggedItem->HasValidCompositeActor() && DraggedItem->CompositeActor.Get() == InTreeItem->CompositeActor.Get())
		{
			if (!InTreeItem->HasValidCompositeLayer())
			{
				return EItemDropZone::BelowItem;
			}

			return InItemDropZone == EItemDropZone::OntoItem ? EItemDropZone::AboveItem : InItemDropZone;
		}

		return TOptional<EItemDropZone>();
	}

	/** Raised when the user has dropped something onto this item */
	FReply HandleAcceptDrop(const FDragDropEvent& InDragDropEvent, EItemDropZone InItemDropZone, FTreeItemPtr InTreeItem)
	{
		TSharedPtr<FCompositeLayerDragDropOp> DragDropOp = InDragDropEvent.GetOperationAs<FCompositeLayerDragDropOp>();

		if (!DragDropOp.IsValid() || !DragDropOp->DraggedItem.IsValid())
		{
			return FReply::Unhandled();
		}

		FTreeItemPtr DraggedItem = DragDropOp->DraggedItem.Pin();

		if (DraggedItem->IsPassItem())
		{
			if (OnPassesMoved.IsBound())
			{
				// Dropping onto a layer row inserts the passes at the top of that layer's pass list (a plate's list comes from the
				// Add Passes To Plate Layer setting). The index is taken
				// before the dragged passes are removed; OnPassesMoved adjusts it for removals from the same list.
				int32 DestIndex = 0;
				FTreeItemPtr TargetItem = ResolveRowDropTarget(InTreeItem);
				if (InTreeItem->IsPassListHeaderItem())
				{
					TargetItem = SCompositePanelLayerTree::MakeSeparatorDropTarget(InTreeItem, InItemDropZone == EItemDropZone::AboveItem, DestIndex);
				}
				else if (InTreeItem->IsPassItem())
				{
					DestIndex = InItemDropZone == EItemDropZone::AboveItem ? InTreeItem->PassIndex : InTreeItem->PassIndex + 1;
				}

				if (!TargetItem.IsValid())
				{
					return FReply::Unhandled();
				}

				OnPassesMoved.Execute(DragDropOp->GetDraggedPassItems(), TargetItem, DestIndex);
				return FReply::Handled();
			}

			return FReply::Unhandled();
		}

		if (OnLayerMoved.IsBound())
		{
			int32 DestIndex = InItemDropZone == EItemDropZone::AboveItem ? InTreeItem->LayerIndex: InTreeItem->LayerIndex + 1;

			// If the destination is further down than the item being moved, we must subtract one from the destination index
			// to account for the removal of the original item
			if (DestIndex > DraggedItem->LayerIndex)
			{
				--DestIndex;
			}

			OnLayerMoved.Execute(DraggedItem, DestIndex);
			return FReply::Handled();
		}

		return FReply::Unhandled();
	}

	/** Gets the pass list a pass drop on the given row goes to, taking into account whether the row shows its children */
	FTreeItemPtr ResolveRowDropTarget(const FTreeItemPtr& InTreeItem) const
	{
		TSharedPtr<ITypedTableView<FTreeItemPtr>> OwnerTable = OwnerTablePtr.Pin();
		const bool bShowsChildren = OwnerTable.IsValid() && InTreeItem.IsValid() && OwnerTable->Private_IsItemExpanded(InTreeItem);
		return SCompositePanelLayerTree::ResolvePassDropTarget(InTreeItem, bShowsChildren);
	}

	/** Tells the tree which row was pressed before the base row changes the selection */
	virtual FReply OnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override
	{
		// Header rows can't be selected; swallow the press so clicking one doesn't clear the selection
		if (TreeItem.IsValid() && TreeItem->IsPassListHeaderItem())
		{
			return FReply::Handled();
		}

		OnRowPressed.ExecuteIfBound(TreeItem);
		return SMultiColumnTableRow::OnMouseButtonDown(InGeometry, InMouseEvent);
	}

	/** Header rows also swallow the release, which is where the tree handles a right-click */
	virtual FReply OnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override
	{
		if (TreeItem.IsValid() && TreeItem->IsPassListHeaderItem())
		{
			return FReply::Handled();
		}
		return SMultiColumnTableRow::OnMouseButtonUp(InGeometry, InMouseEvent);
	}

	/** Raised when a drag operation leaves this row, clearing any per-target decorator feedback */
	virtual void OnDragLeave(const FDragDropEvent& DragDropEvent) override
	{
		if (TSharedPtr<FCompositeLayerDragDropOp> DragDropOp = DragDropEvent.GetOperationAs<FCompositeLayerDragDropOp>())
		{
			DragDropOp->ResetToDefaultToolTip();
		}

		SMultiColumnTableRow::OnDragLeave(DragDropEvent);
	}

private:
	/** The tree item this widget is outputting */
	FTreeItemPtr TreeItem;

	/** Text block widget used to display the tree item's name */
	TSharedPtr<SInlineEditableTextBlock> NameTextBlock;

	/** Image widget used for the 'Solo' option button */
	TSharedPtr<SImage> SoloButtonImage;

	/** Raised when a composite actor is set to the active composite actor */
	FOnCompositeActorActivated OnCompositeActorActivated;
	
	/** Callback that is raised when the layer's "solo" flag is enabled */
	FOnLayerSoloToggled OnLayerSoloToggled;

	/** Callback that is raised when a layer is moved via a drag and drop operation */
	FOnLayerMoved OnLayerMoved;

	/** Callback that is raised when a pass is moved to a new position or layer via a drag and drop operation */
	FOnPassesMoved OnPassesMoved;

	/** Raised when a mouse button goes down on this row, before the tree updates its selection */
	FOnRowPressed OnRowPressed;

	/** Raised after the row's item is renamed, so the tree can re-run its search filter on the new name */
	FSimpleDelegate OnItemRenamed;
};

bool SCompositePanelLayerTree::FCompositeActorTreeItem::IsActorItem() const
{
	return LayerIndex == INDEX_NONE;
}

bool SCompositePanelLayerTree::FCompositeActorTreeItem::IsLayerItem() const
{
	return LayerIndex != INDEX_NONE && PassIndex == INDEX_NONE && !IsPassListHeaderItem();
}

bool SCompositePanelLayerTree::FCompositeActorTreeItem::IsPassItem() const
{
	return PassIndex != INDEX_NONE;
}

bool SCompositePanelLayerTree::FCompositeActorTreeItem::IsMediaSeparatorItem() const
{
	return bIsMediaSeparator;
}

bool SCompositePanelLayerTree::FCompositeActorTreeItem::IsPassListHeaderItem() const
{
	return bIsMediaSeparator || bIsLayerPassesHeader;
}

bool SCompositePanelLayerTree::FCompositeActorTreeItem::HasValidCompositeActor() const
{
	return CompositeActor.IsValid();
}

bool SCompositePanelLayerTree::FCompositeActorTreeItem::HasValidCompositeLayer() const
{
	// An empty layer slot is still a layer row: its slot holds null, as does the row's layer
	return CompositeActor.IsValid() && CompositeActor->CompositeLayers.IsValidIndex(LayerIndex)
		&& CompositeActor->CompositeLayers[LayerIndex] == Layer.Get();
}

bool SCompositePanelLayerTree::FCompositeActorTreeItem::IsCurrentPassSlot() const
{
	TSharedPtr<ICompositePassListOwner> Owner = HasValidCompositeLayer() ? GetPassListOwner() : nullptr;
	if (!Owner.IsValid())
	{
		return false;
	}

	const TArray<TObjectPtr<UCompositePassBase>>& Passes = Owner->GetPassesForGroup(INDEX_NONE);
	return Passes.IsValidIndex(PassIndex) && Passes[PassIndex] == Pass.Get();
}

bool SCompositePanelLayerTree::FCompositeActorTreeItem::HasValidCompositePass() const
{
	TSharedPtr<ICompositePassListOwner> Owner = GetPassListOwner();
	return HasValidCompositeLayer() && Pass.IsValid() && Owner.IsValid()
		&& Owner->GetPass(INDEX_NONE, PassIndex) == Pass.Get();
}

UCompositeLayerBase* SCompositePanelLayerTree::FCompositeActorTreeItem::GetCompositeLayer() const
{
	return Layer.Get();
}

UCompositePassBase* SCompositePanelLayerTree::FCompositeActorTreeItem::GetCompositePass() const
{
	return Pass.Get();
}

UObject* SCompositePanelLayerTree::FCompositeActorTreeItem::GetObject() const
{
	if (IsPassListHeaderItem()) { return nullptr; }
	if (IsPassItem()) { return GetCompositePass(); }
	if (IsLayerItem()) { return GetCompositeLayer(); }
	return CompositeActor.Get();
}

TSharedPtr<ICompositePassListOwner> SCompositePanelLayerTree::FCompositeActorTreeItem::GetPassListOwner() const
{
	UCompositeLayerBase* OwnerLayer = GetCompositeLayer();
	if (!OwnerLayer) { return nullptr; }
	if (bMediaPass)
	{
		UCompositeLayerPlate* Plate = Cast<UCompositeLayerPlate>(OwnerLayer);
		if (Plate) { return MakeShared<FCompositePlatePassListOwner>(Plate); }
		return nullptr;
	}
	return MakeShared<FCompositeLayerPassListOwner>(OwnerLayer);
}

FProperty* SCompositePanelLayerTree::FCompositeActorTreeItem::GetPassListProperty() const
{
	return bMediaPass || IsMediaSeparatorItem()
		? FindFProperty<FProperty>(UCompositeLayerPlate::StaticClass(), GET_MEMBER_NAME_CHECKED(UCompositeLayerPlate, MediaPasses))
		: FindFProperty<FProperty>(UCompositeLayerBase::StaticClass(), GET_MEMBER_NAME_CHECKED(UCompositeLayerBase, LayerPasses));
}

SCompositePanelLayerTree::FCompositeActorTreeItemPtr SCompositePanelLayerTree::MakeSeparatorDropTarget(
	const FCompositeActorTreeItemPtr& InSeparatorItem, bool bInAbove, int32& OutDestIndex)
{
	OutDestIndex = 0;
	if (!InSeparatorItem.IsValid() || !InSeparatorItem->IsPassListHeaderItem() || !InSeparatorItem->HasValidCompositeLayer())
	{
		return nullptr;
	}

	FCompositeActorTreeItemPtr Target = MakeShared<FCompositeActorTreeItem>(*InSeparatorItem);
	Target->bIsMediaSeparator = false;
	Target->bIsLayerPassesHeader = false;
	Target->Children.Empty();
	if (InSeparatorItem->bIsLayerPassesHeader)
	{
		// The Layer Passes header sits right under the plate row, so any drop on it goes to the top of the layer passes
		Target->bMediaPass = false;
		return Target;
	}

	Target->bMediaPass = !bInAbove;
	if (bInAbove)
	{
		OutDestIndex = InSeparatorItem->GetCompositeLayer()->LayerPasses.Num();
	}
	return Target;
}

void SCompositePanelLayerTree::Construct(const FArguments& InArgs)
{
	OnSelectionChanged = InArgs._OnSelectionChanged;
	OnLayerStateChanged = InArgs._OnLayerStateChanged;

	if (GEditor)
	{
		GEditor->RegisterForUndo(this);
	}

	if (GEngine)
	{
		GEngine->OnLevelActorAdded().AddSP(this, &SCompositePanelLayerTree::OnActorAddedToLevel);
		GEngine->OnLevelActorListChanged().AddSP(this, &SCompositePanelLayerTree::OnLevelActorListChanged);
		GEngine->OnLevelActorDeleted().AddSP(this, &SCompositePanelLayerTree::OnActorRemovedFromLevel);
	}
	
	FEditorDelegates::MapChange.AddSP(this, &SCompositePanelLayerTree::OnMapChange);
	FEditorDelegates::NewCurrentLevel.AddSP(this, &SCompositePanelLayerTree::OnNewCurrentLevel);
	FWorldDelegates::LevelAddedToWorld.AddSP(this, &SCompositePanelLayerTree::OnLevelAdded);
	FWorldDelegates::LevelRemovedFromWorld.AddSP(this, &SCompositePanelLayerTree::OnLevelRemoved);
	FCoreUObjectDelegates::OnObjectsReplaced.AddSP(this, &SCompositePanelLayerTree::OnObjectReplaced);
	FCoreUObjectDelegates::OnObjectsReinstanced.AddSP(this, &SCompositePanelLayerTree::OnObjectReplaced);
	FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(this, &SCompositePanelLayerTree::OnObjectPropertyChanged);
	FEditorDelegates::PostPIEStarted.AddSP(this, &SCompositePanelLayerTree::OnPostPIEStarted);
	FEditorDelegates::EndPIE.AddSP(this, &SCompositePanelLayerTree::OnEndPIE);

	CommandList = MakeShared<FUICommandList>();
	BindCommands();
	
	ChildSlot
	[
		SNew(SVerticalBox)

		+SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.0f, 8.0f, 8.0f, 4.0f)
		[
			SAssignNew(Toolbar, SCompositePanelLayerTreeToolbar)
			.CanAddLayer(this, &SCompositePanelLayerTree::CanAddLayer)
			.CanAddPass(this, &SCompositePanelLayerTree::CanAddPassFromToolbar)
			.CanPilotCamera(this, &SCompositePanelLayerTree::CanPilotCamera)
			.IsPilotingCamera(this, &SCompositePanelLayerTree::IsPilotingCamera)
			.OnPilotCameraToggled(this, &SCompositePanelLayerTree::OnPilotCameraToggled)
			.MeshVisualizationMode(this, &SCompositePanelLayerTree::GetMeshVisualizationMode)
			.OnMeshVisualizationModeChanged(this, &SCompositePanelLayerTree::SetMeshVisualizationMode)
			.OnFilterChanged(this, &SCompositePanelLayerTree::OnFilterChanged)
			.OnCompositeActorAdded(this, &SCompositePanelLayerTree::AddCompositeActor)
			.OnLayerAdded(this, &SCompositePanelLayerTree::OnLayerAdded)
			.OnFillAddPassMenu(this, &SCompositePanelLayerTree::FillToolbarAddPassMenu)
		]

		+SVerticalBox::Slot()
		[
			SNew(SWidgetSwitcher)
			.WidgetIndex_Lambda([this]{ return CompositeActorTreeItems.IsEmpty() ? 0 : 1; })

			+SWidgetSwitcher::Slot()
			[
				SNew(SVerticalBox)

				+SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0, 12.0, 0.0, 8.0)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("AddCompositeActorLabel", "Add a Composite Actor"))
					.Font(FCoreStyle::GetDefaultFontStyle("Italic", 10))
				]

				+SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(0.0, 0.0, 12.0, 0.0)
				[
					SNew(SButton)
					.OnClicked_Lambda([this](){ AddCompositeActor(); return FReply::Handled(); })
					[
						SNew(SHorizontalBox)
						
						+SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(FMargin(0, 1))
						[
							SNew(SImage)
							.Image(FSlateIconFinder::FindIconBrushForClass(ACompositeActor::StaticClass()))
						]
						
						+SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						.AutoWidth()
						.Padding(FMargin(2, 0, 0, 0))
						[
							SNew(STextBlock)
							.Text(LOCTEXT("PlaceCompositeActorButtonLabel", "Place Composite Actor"))
						]
					]
				]
			]

			+SWidgetSwitcher::Slot()
			[
				SAssignNew(TreeView, STreeView<FCompositeActorTreeItemPtr>)
				.TreeItemsSource(&FilteredCompositeActorTreeItems)
				.HeaderRow(
					SNew(SHeaderRow)

					+SHeaderRow::Column(CompositePanelLayerTree::LayerTreeColumn_Active)
					.DefaultLabel(FText::GetEmpty())
					.FixedWidth(24.0f)
					.HAlignHeader(HAlign_Center)
					.VAlignHeader(VAlign_Center)
					.HAlignCell(HAlign_Center)
					.VAlignCell(VAlign_Center)
					[
						SNew(SCheckBox)
							.Style(FAppStyle::Get(), "RadioButton")
							.ToolTipText(LOCTEXT("HeaderActiveTooltip", "Toggle the active composite actor"))
							.IsChecked(this, &SCompositePanelLayerTree::GetGlobalActiveCheckState)
							.OnCheckStateChanged(this, &SCompositePanelLayerTree::OnGlobalActiveCheckStateChanged)
					]
					
					+SHeaderRow::Column(CompositePanelLayerTree::LayerTreeColumn_Enabled)
					.DefaultLabel(FText::GetEmpty())
					.FixedWidth(24.0f)
					.HAlignHeader(HAlign_Center)
					.VAlignHeader(VAlign_Center)
					.HAlignCell(HAlign_Center)
					.VAlignCell(VAlign_Center)
					[
						SNew(SCheckBox)
						.ToolTipText(LOCTEXT("HeaderEnabledTooltip", "Toggle enabled state of actors, layers, and passes matching the search"))
						.IsChecked(this, &SCompositePanelLayerTree::GetGlobalEnabledCheckState)
						.OnCheckStateChanged(this, &SCompositePanelLayerTree::OnGlobalEnabledCheckStateChanged)
					]
					
					+SHeaderRow::Column(CompositePanelLayerTree::LayerTreeColumn_Solo)
					.DefaultLabel(FText::GetEmpty())
					.FixedWidth(24.0f)
					.HAlignHeader(HAlign_Center)
					.VAlignHeader(VAlign_Center)
					.HAlignCell(HAlign_Center)
					.VAlignCell(VAlign_Center)
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush("MediaAsset.AssetActions.Solo.Small"))
						.ToolTipText(LOCTEXT("HeaderSoloTooltip", "Soloed layer"))
						.ColorAndOpacity(FSlateColor::UseForeground())
					]
					
					+SHeaderRow::Column(CompositePanelLayerTree::LayerTreeColumn_Name)
					.DefaultLabel(LOCTEXT("LayerTreeColumnLabel", "Item"))
					.FillWidth(0.55)

					+SHeaderRow::Column(CompositePanelLayerTree::LayerTreeColumn_Type)
					.DefaultLabel(LOCTEXT("TypeTreeColumnLabel", "Type"))
					.FillWidth(0.3)

					+SHeaderRow::Column(CompositePanelLayerTree::LayerTreeColumn_Operation)
					.DefaultLabel(LOCTEXT("OperationTreeColumnLabel", "Operation"))
					.FillWidth(0.15)
				)
				.OnGenerateRow_Lambda([this](FCompositeActorTreeItemPtr InTreeItem, const TSharedRef<STableViewBase>& InOwnerTable)
				{
					return SNew(SCompositePanelLayerTreeItemRow, InOwnerTable, InTreeItem)
						.OnCompositeActorActivated(this, &SCompositePanelLayerTree::OnCompositeActorActivated)
						.OnLayerSoloToggled(this, &SCompositePanelLayerTree::OnLayerSoloToggled)
						.OnLayerMoved(this, &SCompositePanelLayerTree::OnLayerMoved)
						.OnPassesMoved(this, &SCompositePanelLayerTree::OnPassesMoved)
						.OnRowPressed_Lambda([this](const FCompositeActorTreeItemPtr& InPressedItem) { LastPressedItem = InPressedItem; })
						.OnItemRenamed(this, &SCompositePanelLayerTree::OnFilterChanged);
				})
				.OnGetChildren_Lambda([](FCompositeActorTreeItemPtr InTreeItem, TArray<FCompositeActorTreeItemPtr>& OutChildren)
				{
					if (InTreeItem.IsValid())
					{
						for (FCompositeActorTreeItemPtr& Child : InTreeItem->Children)
						{
							if (Child.IsValid() && !Child->bFilteredOut)
							{
								OutChildren.Add(Child);
							}
						}
					}
				})
				.OnIsSelectableOrNavigable_Lambda([](FCompositeActorTreeItemPtr InTreeItem)
				{
					return InTreeItem.IsValid() && !InTreeItem->IsPassListHeaderItem();
				})
				.OnSelectionChanged(this, &SCompositePanelLayerTree::OnLayerSelectionChanged)
				.OnExpansionChanged(this, &SCompositePanelLayerTree::OnTreeItemExpansionChanged)
				.OnContextMenuOpening(this, &SCompositePanelLayerTree::CreateTreeContextMenu)
			]
		]

		+SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(FooterContainer, SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("Brushes.Header"))
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			.Padding(FMargin(14, 9))
			[
				SNew( STextBlock )
				.Text(this, &SCompositePanelLayerTree::GetFilterStatusText)
				.ColorAndOpacity(this, &SCompositePanelLayerTree::GetFilterStatusTextColor)
			]
		]
	];

	FillCompositeActorTree();
}

SCompositePanelLayerTree::~SCompositePanelLayerTree()
{
	// Intentionally leave the MeshVisualization MPC scalar at the value resolved from the persisted mode.
	// Forcing it to 0 here would desync the on-screen grid from the saved MeshVisualizationMode: the grid would
	// look off after the panel/editor closes while the setting still says Enabled, then "reactivate itself" on the
	// next launch when Tick re-reads the persisted mode. The final Tick already wrote the correct scalar for the
	// current mode, so the displayed state stays consistent with what is persisted.

	FEditorDelegates::MapChange.RemoveAll(this);
	FEditorDelegates::NewCurrentLevel.RemoveAll(this);
	FWorldDelegates::LevelAddedToWorld.RemoveAll(this);
	FWorldDelegates::LevelRemovedFromWorld.RemoveAll(this);
	FCoreUObjectDelegates::OnObjectsReplaced.RemoveAll(this);
	FCoreUObjectDelegates::OnObjectsReinstanced.RemoveAll(this);
	FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
	FEditorDelegates::PostPIEStarted.RemoveAll(this);
	FEditorDelegates::EndPIE.RemoveAll(this);

	if (GEngine)
	{
		GEngine->OnLevelActorAdded().RemoveAll(this);
		GEngine->OnLevelActorListChanged().RemoveAll(this);
		GEngine->OnLevelActorDeleted().RemoveAll(this);
	}

	if (GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}
}

void SCompositePanelLayerTree::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// Update the IsPilotingCamera flag by checking that the current piloted actor is the active composite actor's camera
	bCachedIsPilotingCamera = false;

	AActor* CompositeCameraActor = GetActiveCompositeActorCamera();
	if (IsValid(CompositeCameraActor))
	{
		if (ULevelEditorSubsystem* LevelEditorSubsystem = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>())
		{
			bCachedIsPilotingCamera = CompositeCameraActor == LevelEditorSubsystem->GetPilotLevelActor();
		}
	}

	UpdateMeshVisualizationMPC();
}

ECompositeMeshVisualizationMode SCompositePanelLayerTree::GetMeshVisualizationMode() const
{
	return GetDefault<UCompositeEditorPanelSettings>()->MeshVisualizationMode;
}

void SCompositePanelLayerTree::SetMeshVisualizationMode(ECompositeMeshVisualizationMode InMode)
{
	UCompositeEditorPanelSettings* Settings = GetMutableDefault<UCompositeEditorPanelSettings>();
	if (Settings->MeshVisualizationMode == InMode)
	{
		return;
	}

	Settings->MeshVisualizationMode = InMode;
	Settings->SaveConfig();

	UpdateMeshVisualizationMPC();
}

void SCompositePanelLayerTree::UpdateMeshVisualizationMPC()
{
	if (!GEditor)
	{
		return;
	}

	// Write the visualization scalar to whichever world the panel currently reflects so the overlay is correct in PIE.
	UWorld* World = CompositeEditorPanelWorld::ResolvePanelWorld();
	if (!World)
	{
		return;
	}

	// Each editor world owns its own MPC instance starting at the asset's defaults, so invalidate the cache on world swap.
	if (CachedVisualizationWorld.Get() != World)
	{
		LastWrittenMeshVisualization.Reset();
		CachedVisualizationWorld = World;
	}

	const ECompositeMeshVisualizationMode Mode = GetMeshVisualizationMode();
	const float NewValue = UE::CompositeEditor::Private::ResolveMeshVisualizationValue(Mode, bCachedIsPilotingCamera);

	if (LastWrittenMeshVisualization.IsSet() && LastWrittenMeshVisualization.GetValue() == NewValue)
	{
		return;
	}

	if (!CachedVisualizationMPC.IsValid())
	{
		CachedVisualizationMPC = Cast<UMaterialParameterCollection>(
			FSoftObjectPath(UE::CompositeEditor::Private::CompositeMPCPath).TryLoad());
	}

	UMaterialParameterCollection* MPC = CachedVisualizationMPC.Get();
	if (!MPC)
	{
		return;
	}

	UKismetMaterialLibrary::SetScalarParameterValue(
		World, MPC, FName(UE::CompositeEditor::Private::MeshVisualizationParameterName), NewValue);

	LastWrittenMeshVisualization = NewValue;
}

FReply SCompositePanelLayerTree::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (this->CommandList->ProcessCommandBindings(InKeyEvent))
	{
		return FReply::Handled();
	}
	
	return FReply::Unhandled();
}

void SCompositePanelLayerTree::PostUndo(bool bSuccess)
{
	constexpr bool bPreserveSelection = true;
	FillCompositeActorTree(bPreserveSelection);

	VerifyActiveCompositeActorPiloting();
}

void SCompositePanelLayerTree::PostRedo(bool bSuccess)
{
	PostUndo(bSuccess);
}

void SCompositePanelLayerTree::SelectCompositeActors(const TArray<TWeakObjectPtr<ACompositeActor>>& InCompositeActors)
{
	if (!TreeView.IsValid())
	{
		return;
	}

	TreeView->ClearSelection();
	
	for (const TWeakObjectPtr<ACompositeActor>& Actor : InCompositeActors)
	{
		FCompositeActorTreeItemPtr* TreeItem = CompositeActorTreeItems.FindByPredicate([&Actor](const FCompositeActorTreeItemPtr& InTreeItem)
		{
			return InTreeItem.IsValid() && InTreeItem->CompositeActor == Actor.Get();
		});

		if (TreeItem)
		{
			TreeView->SetItemSelection(*TreeItem, true);
		}
	}
}

void SCompositePanelLayerTree::RevealObjects(const TArray<UObject*>& InObjects)
{
	// A search that hides any of them is cleared, so the tree keeps the selection
	bool bAnyFilteredOut = false;
	for (const FCompositeActorTreeItemPtr& ActorItem : CompositeActorTreeItems)
	{
		bAnyFilteredOut |= ActorItem->bFilteredOut && InObjects.Contains(ActorItem->GetObject());
		for (const FCompositeActorTreeItemPtr& LayerItem : ActorItem->Children)
		{
			bAnyFilteredOut |= LayerItem->bFilteredOut && InObjects.Contains(LayerItem->GetObject());
			for (const FCompositeActorTreeItemPtr& PassItem : LayerItem->Children)
			{
				bAnyFilteredOut |= PassItem->bFilteredOut && PassItem->GetObject() && InObjects.Contains(PassItem->GetObject());
			}
		}
	}
	if (bAnyFilteredOut && Toolbar.IsValid())
	{
		Toolbar->ClearFilter();
	}

	SelectObjects(InObjects);
}

void SCompositePanelLayerTree::SelectObjects(const TArray<UObject*>& InObjects, bool bRevealSelection)
{
	if (!TreeView.IsValid()) { return; }

	// Like clicks, a selection holds either passes or actors and layers, never both: copy, cut, duplicate and the details
	// panel rely on it. Passes are the most specific, so they win (e.g. the Color Grading mixer sends an actor and its pass).
	auto IsPassObject = [](const UObject* InObject) { return InObject && InObject->IsA<UCompositePassBase>() && !InObject->IsA<UCompositeLayerBase>(); };
	const bool bSelectPasses = InObjects.ContainsByPredicate(IsPassObject);
	TArray<UObject*> ObjectsToSelect = InObjects.FilterByPredicate([&IsPassObject, bSelectPasses](const UObject* InObject)
	{
		return InObject && IsPassObject(InObject) == bSelectPasses;
	});

	{
		TGuardValue<bool> Guard(bSilenceSelectionChanges, true);
		TreeView->ClearSelection();
		// Search every row, including ones the filter hides, so selections made elsewhere (e.g. the Color Grading mixer) are kept
		for (const FCompositeActorTreeItemPtr& Actor : CompositeActorTreeItems)
		{
			if (ObjectsToSelect.Contains(Actor->GetObject())) { TreeView->SetItemSelection(Actor, true); }
			for (const FCompositeActorTreeItemPtr& Layer : Actor->Children)
			{
				if (ObjectsToSelect.Contains(Layer->GetObject()))
				{
					if (bRevealSelection) { TreeView->SetItemExpansion(Actor, true); }
					TreeView->SetItemSelection(Layer, true);
				}
				for (const FCompositeActorTreeItemPtr& Pass : Layer->Children)
				{
					if (Pass->GetObject() && ObjectsToSelect.Contains(Pass->GetObject()))
					{
						if (bRevealSelection) { TreeView->SetItemExpansion(Actor, true); }
						if (bRevealSelection) { TreeView->SetItemExpansion(Layer, true); }
						TreeView->SetItemSelection(Pass, true);
					}
				}
			}
		}
	}
	InvokeLayerSelectionChanged();
}

TArray<UObject*> SCompositePanelLayerTree::GetSelectedObjects()
{
	TArray<UObject*> Objects;
	if (TreeView.IsValid())
	{
		for (const FCompositeActorTreeItemPtr& Item : TreeView->GetSelectedItems())
		{
			if (Item.IsValid() && Item->GetObject()) { Objects.AddUnique(Item->GetObject()); }
		}
	}
	return Objects;
}

float SCompositePanelLayerTree::GetMinimumHeight() const
{
	float RowsHeight = 0.0f;
	for (const FCompositeActorTreeItemPtr& Actor : FilteredCompositeActorTreeItems)
	{
		RowsHeight += 18.0f;
		if (!TreeView->IsItemExpanded(Actor)) { continue; }
		for (const FCompositeActorTreeItemPtr& LayerItem : Actor->Children)
		{
			if (LayerItem->bFilteredOut) { continue; }
			RowsHeight += 18.0f;
			if (!TreeView->IsItemExpanded(LayerItem)) { continue; }
			for (const FCompositeActorTreeItemPtr& PassItem : LayerItem->Children)
			{
				if (!PassItem->bFilteredOut) { RowsHeight += PassItem->IsPassListHeaderItem() ? CompositePanelLayerTree::PassListHeaderRowHeight : 18.0f; }
			}
		}
	}
	const float ToolbarHeight = Toolbar->GetCachedGeometry().GetLocalSize().Y + 12.0f;
	const float FooterHeight = FooterContainer->GetCachedGeometry().GetLocalSize().Y;
	return ToolbarHeight + 24.0f + FMath::Clamp(RowsHeight, 48.0f, 360.0f) + FooterHeight + 2.0f;
}

void SCompositePanelLayerTree::BindCommands()
{
	CommandList->MapAction(FGenericCommands::Get().Copy,
		FExecuteAction::CreateSP(this, &SCompositePanelLayerTree::CopySelectedItems),
		FCanExecuteAction::CreateSP(this, &SCompositePanelLayerTree::CanCopySelectedItems));

	CommandList->MapAction(FGenericCommands::Get().Cut,
		FExecuteAction::CreateSP(this, &SCompositePanelLayerTree::CutSelectedItems),
		FCanExecuteAction::CreateSP(this, &SCompositePanelLayerTree::CanCutSelectedItems));

	CommandList->MapAction(FGenericCommands::Get().Paste,
		FExecuteAction::CreateSP(this, &SCompositePanelLayerTree::PasteSelectedItems),
		FCanExecuteAction::CreateSP(this, &SCompositePanelLayerTree::CanPasteSelectedItems));

	CommandList->MapAction(FGenericCommands::Get().Duplicate,
	FExecuteAction::CreateSP(this, &SCompositePanelLayerTree::DuplicateSelectedItems),
	FCanExecuteAction::CreateSP(this, &SCompositePanelLayerTree::CanDuplicateSelectedItems));
	
	CommandList->MapAction(FGenericCommands::Get().Delete,
		FExecuteAction::CreateSP(this, &SCompositePanelLayerTree::DeleteSelectedItems),
		FCanExecuteAction::CreateSP(this, &SCompositePanelLayerTree::CanDeleteSelectedItems));
		
	CommandList->MapAction(FGenericCommands::Get().Rename,
		FUIAction(FExecuteAction::CreateSP(this, &SCompositePanelLayerTree::RenameSelectedItem),
		FCanExecuteAction::CreateSP(this, &SCompositePanelLayerTree::CanRenameSelectedItem)));

	CommandList->MapAction(FCompositeEditorCommands::Get().Enable,
		FExecuteAction::CreateSP(this, &SCompositePanelLayerTree::EnableSelectedItems),
		FCanExecuteAction::CreateSP(this, &SCompositePanelLayerTree::CanEnableSelectedItems));
}

void SCompositePanelLayerTree::FillCompositeActorTree(bool bPreserveSelection)
{
	// Forget collapsed layers that no longer exist
	for (auto It = CollapsedLayerItems.CreateIterator(); It; ++It)
	{
		if (!It->IsValid()) { It.RemoveCurrent(); }
	}

	const TArray<UObject*> Selection = bPreserveSelection ? GetSelectedObjects() : TArray<UObject*>();
	const TArray<FEmptySlotKey> EmptySlotSelection = bPreserveSelection ? GetSelectedEmptySlots() : TArray<FEmptySlotKey>();

	CompositeActorTreeItems.Empty();
	FilteredCompositeActorTreeItems.Empty();
	
	if (!GEditor)
	{
		return;
	}

	// The panel reflects the resolver's target world (editor world by default, PIE world when opted-in during PIE).
	if (const UWorld* World = CompositeEditorPanelWorld::ResolvePanelWorld())
	{
		for (TActorIterator<ACompositeActor> It(World); It; ++It)
		{
			ACompositeActor* CompositeActor = *It;
			if (!IsValid(CompositeActor))
			{
				continue;
			}
			
			FCompositeActorTreeItemPtr NewActorTreeItem = MakeShared<FCompositeActorTreeItem>();
			NewActorTreeItem->CompositeActor = CompositeActor;
			NewActorTreeItem->bFilteredOut = Toolbar.IsValid() ? !Toolbar->ItemPassesFilters(NewActorTreeItem) : false;

			FillCompositeActorTreeItem(NewActorTreeItem);

			const bool bAnyChildPassesFilter = NewActorTreeItem->Children.ContainsByPredicate([](const FCompositeActorTreeItemPtr& InChildItem)
			{
				return !InChildItem->bFilteredOut;
			});
			
			CompositeActorTreeItems.Add(NewActorTreeItem);
			if (!NewActorTreeItem->bFilteredOut || bAnyChildPassesFilter)
			{
				FilteredCompositeActorTreeItems.Add(NewActorTreeItem);
			}
		}
	}

	RefreshAndExpandTreeView();

	// Restoring the selection keeps the rows the user collapsed collapsed
	SelectObjects(Selection, /* bRevealSelection */ false);
	SelectEmptySlots(EmptySlotSelection);
}

TArray<SCompositePanelLayerTree::FEmptySlotKey> SCompositePanelLayerTree::GetSelectedEmptySlots() const
{
	TArray<FEmptySlotKey> Keys;
	if (TreeView.IsValid())
	{
		for (const FCompositeActorTreeItemPtr& Item : TreeView->GetSelectedItems())
		{
			if (Item.IsValid() && !Item->IsActorItem() && !Item->IsPassListHeaderItem() && !Item->GetObject())
			{
				Keys.Add({ Item->CompositeActor, Item->Layer, Item->LayerIndex, Item->PassIndex, Item->bMediaPass });
			}
		}
	}
	return Keys;
}

void SCompositePanelLayerTree::SelectEmptySlots(const TArray<FEmptySlotKey>& InKeys)
{
	if (InKeys.IsEmpty() || !TreeView.IsValid())
	{
		return;
	}

	// Empty slots have no object to select by, so they are matched by position and only rejoin a selection of the same kind
	const TArray<FCompositeActorTreeItemPtr> Current = TreeView->GetSelectedItems();
	bool bAdded = false;
	{
		TGuardValue<bool> Guard(bSilenceSelectionChanges, true);
		for (const FCompositeActorTreeItemPtr& ActorItem : CompositeActorTreeItems)
		{
			for (const FCompositeActorTreeItemPtr& LayerItem : ActorItem->Children)
			{
				TArray<FCompositeActorTreeItemPtr> Rows = LayerItem->Children;
				Rows.Insert(LayerItem, 0);
				for (const FCompositeActorTreeItemPtr& Row : Rows)
				{
					if (Row->GetObject() || Row->IsPassListHeaderItem())
					{
						continue;
					}
					const bool bMatches = InKeys.ContainsByPredicate([&Row](const FEmptySlotKey& Key)
					{
						// An empty pass entry belongs to a layer object, which keeps it right across layer reordering; an empty layer
						// slot has no layer, so it goes by index
						const bool bSameLayer = Key.Layer.IsValid() ? Key.Layer == Row->Layer : (Key.Actor == Row->CompositeActor && Key.LayerIndex == Row->LayerIndex);
						return bSameLayer && Key.PassIndex == Row->PassIndex && Key.bMediaPass == Row->bMediaPass;
					});
					const bool bSameKind = !Current.ContainsByPredicate([&Row](const FCompositeActorTreeItemPtr& Other) { return Other->IsPassItem() != Row->IsPassItem(); });
					if (bMatches && bSameKind)
					{
						TreeView->SetItemSelection(Row, true);
						bAdded = true;
					}
				}
			}
		}
	}
	if (bAdded)
	{
		InvokeLayerSelectionChanged();
	}
}

void SCompositePanelLayerTree::FillCompositeActorTreeItem(FCompositeActorTreeItemPtr& InOutTreeItem)
{
	if (!InOutTreeItem.IsValid())
	{
		return;
	}
	
	InOutTreeItem->Children.Empty();

	if (TStrongObjectPtr<ACompositeActor> CompositeActor = InOutTreeItem->CompositeActor.Pin())
	{
		for (int32 Index = 0; Index < CompositeActor->CompositeLayers.Num(); ++Index)
		{
			FCompositeActorTreeItemPtr NewLayerTreeItem = MakeShared<FCompositeActorTreeItem>();
			NewLayerTreeItem->CompositeActor = CompositeActor.Get();
			NewLayerTreeItem->LayerIndex = Index;
			NewLayerTreeItem->Layer = CompositeActor->CompositeLayers[Index];
			NewLayerTreeItem->bFilteredOut = Toolbar.IsValid() ? !Toolbar->ItemPassesFilters(NewLayerTreeItem) : false;

			bool bAnyPassPassesFilter = false;
			if (const UCompositeLayerBase* CompositeLayer = NewLayerTreeItem->GetCompositeLayer())
			{
				auto AddPassRows = [&](const TArray<TObjectPtr<UCompositePassBase>>& Passes, bool bMediaPass)
				{
					for (int32 PassIndex = 0; PassIndex < Passes.Num(); ++PassIndex)
					{
						FCompositeActorTreeItemPtr Item = MakeShared<FCompositeActorTreeItem>();
						Item->CompositeActor = CompositeActor.Get();
						Item->Layer = NewLayerTreeItem->Layer;
						Item->LayerIndex = Index;
						Item->PassIndex = PassIndex;
						Item->Pass = Passes[PassIndex];
						Item->bMediaPass = bMediaPass;
						Item->bFilteredOut = Toolbar.IsValid() && !Toolbar->ItemPassesFilters(Item);
						if (!Item->bFilteredOut)
						{
							bAnyPassPassesFilter = true;
						}
						NewLayerTreeItem->Children.Add(Item);
					}
				};
				// Plates with any pass get a header above each of their two lists, shown even when one list is empty so either
				// list can take a drop. Before that, the plate row itself takes drops into the list the Add Passes To Plate Layer setting picks.
				const UCompositeLayerPlate* Plate = Cast<UCompositeLayerPlate>(CompositeLayer);
				const bool bShowPassListHeaders = Plate && (!Plate->LayerPasses.IsEmpty() || !Plate->MediaPasses.IsEmpty());
				auto AddPassListHeader = [&CompositeActor, &NewLayerTreeItem, Index](bool bInMediaHeader)
				{
					FCompositeActorTreeItemPtr Header = MakeShared<FCompositeActorTreeItem>();
					Header->CompositeActor = CompositeActor.Get();
					Header->Layer = NewLayerTreeItem->Layer;
					Header->LayerIndex = Index;
					Header->bIsMediaSeparator = bInMediaHeader;
					Header->bIsLayerPassesHeader = !bInMediaHeader;
					NewLayerTreeItem->Children.Add(Header);
				};

				if (bShowPassListHeaders)
				{
					AddPassListHeader(false);
				}
				AddPassRows(CompositeLayer->LayerPasses, false);
				if (bShowPassListHeaders)
				{
					AddPassListHeader(true);
					AddPassRows(Plate->MediaPasses, true);
				}
			}

			// Keep the layer visible when one of its passes matches the filter so the actor -> layer -> pass chain stays intact
			if (bAnyPassPassesFilter)
			{
				NewLayerTreeItem->bFilteredOut = false;
			}
			// The headers show whenever their plate does
			for (const FCompositeActorTreeItemPtr& Child : NewLayerTreeItem->Children)
			{
				if (Child->IsPassListHeaderItem()) { Child->bFilteredOut = NewLayerTreeItem->bFilteredOut; }
			}

			InOutTreeItem->Children.Add(NewLayerTreeItem);
		}
	}
}

void SCompositePanelLayerTree::RefreshCompositeActorLayers(ACompositeActor* InCompositeActor, bool bRefreshTree, bool bPreserveSelection)
{
	// An actor the tree doesn't show (e.g. in another world) has no rows to refresh, so leave the tree as it is
	FCompositeActorTreeItemPtr* ActorItem = CompositeActorTreeItems.FindByPredicate([InCompositeActor](const FCompositeActorTreeItemPtr& Item)
	{
		return Item.IsValid() && Item->CompositeActor.Get() == InCompositeActor;
	});
	if (!ActorItem)
	{
		return;
	}

	// Preserve by object, never by array index: notifications arrive after the array changed.
	// Rebuilt rows are new items, so a selection that isn't restored here is lost. Empty slots have no object, so they go by position.
	const TArray<UObject*> Selection = bPreserveSelection ? GetSelectedObjects() : TArray<UObject*>();
	const TArray<FEmptySlotKey> EmptySlotSelection = bPreserveSelection ? GetSelectedEmptySlots() : TArray<FEmptySlotKey>();
	FillCompositeActorTreeItem(*ActorItem);
	if (bRefreshTree)
	{
		OnFilterChanged();
		if (bPreserveSelection)
		{
			SelectObjects(Selection, /* bRevealSelection */ false);
			SelectEmptySlots(EmptySlotSelection);
		}
	}
}

void SCompositePanelLayerTree::SelectCompositeActorLayers(ACompositeActor* InCompositeActor, const TArray<int32>& InLayersToSelect)
{
	if (!TreeView.IsValid())
	{
		return;
	}
	
	int32 TreeItemIndex = CompositeActorTreeItems.IndexOfByPredicate([InCompositeActor](const FCompositeActorTreeItemPtr& InTreeItem)
	{
		return InTreeItem.IsValid() && InTreeItem->CompositeActor == InCompositeActor;
	});

	if (TreeItemIndex != INDEX_NONE)
	{
		FCompositeActorTreeItemPtr& CompositeActorTreeItem = CompositeActorTreeItems[TreeItemIndex];
		for (const int32 LayerIndex : InLayersToSelect)
		{
			if (CompositeActorTreeItem->Children.IsValidIndex(LayerIndex))
			{
				TreeView->SetItemSelection(CompositeActorTreeItem->Children[LayerIndex], true);
			}
		}
	}
}

void SCompositePanelLayerTree::SelectCompositeLayerPasses(UCompositeLayerBase* InLayer, const TArray<int32>& InPassesToSelect, bool bMediaPass)
{
	FCompositeActorTreeItem Target;
	Target.Layer = InLayer;
	Target.bMediaPass = bMediaPass;
	TSharedPtr<ICompositePassListOwner> Owner = Target.GetPassListOwner();
	if (!Owner.IsValid()) { return; }
	TArray<UObject*> Objects = GetSelectedObjects();
	for (int32 Index : InPassesToSelect)
	{
		if (UCompositePassBase* Pass = Owner->GetPass(INDEX_NONE, Index)) { Objects.AddUnique(Pass); }
	}
	RevealObjects(Objects);
}

void SCompositePanelLayerTree::RefreshAndExpandTreeView()
{
	if (TreeView.IsValid())
	{
		TreeView->RebuildList();

		for (const FCompositeActorTreeItemPtr& ActorTreeItem : FilteredCompositeActorTreeItems)
		{
			TreeView->SetItemExpansion(ActorTreeItem, true);

			// Layer items default to expanded; restore any expansion state the user explicitly collapsed
			for (const FCompositeActorTreeItemPtr& LayerTreeItem : ActorTreeItem->Children)
			{
				if (!LayerTreeItem.IsValid())
				{
					continue;
				}

				const TWeakObjectPtr<UCompositeLayerBase> LayerKey = LayerTreeItem->Layer;
				TreeView->SetItemExpansion(LayerTreeItem, !CollapsedLayerItems.Contains(LayerKey));
			}
		}
	}
}

void SCompositePanelLayerTree::OnTreeItemExpansionChanged(FCompositeActorTreeItemPtr InTreeItem, bool bIsExpanded)
{
	if (!InTreeItem.IsValid() || !InTreeItem->IsLayerItem())
	{
		return;
	}

	const TWeakObjectPtr<UCompositeLayerBase> LayerKey = InTreeItem->Layer;
	if (bIsExpanded)
	{
		CollapsedLayerItems.Remove(LayerKey);
	}
	else
	{
		CollapsedLayerItems.Add(LayerKey);
	}
}

bool SCompositePanelLayerTree::CanAddLayer() const
{
	if (CompositeActorTreeItems.Num() == 1)
	{
		return CompositeActorTreeItems[0]->CompositeActor.IsValid();
	}

	return TreeView.IsValid() && !TreeView->GetSelectedItems().IsEmpty();
}

bool SCompositePanelLayerTree::CanPilotCamera() const
{
	// Always allow the user to eject regardless of selection if a composite actor's camera is being piloted
	if (bCachedIsPilotingCamera)
	{
		return true;
	}

	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	if (!SelectedItems.IsEmpty())
	{
		// If the active composite actor is not included in the currently selected items, disable the Pilot button
		const bool bSelectionContainsActiveCompositeActor = SelectedItems.ContainsByPredicate([](const FCompositeActorTreeItemPtr& InTreeItem)
		{
			return InTreeItem.IsValid() && InTreeItem->HasValidCompositeActor() && InTreeItem->CompositeActor->GetIsActive();
		});

		if (!bSelectionContainsActiveCompositeActor)
		{
			return false;
		}
	}
	
	AActor* CompositeCameraActor = GetActiveCompositeActorCamera();
	return IsValid(CompositeCameraActor);
}

bool SCompositePanelLayerTree::IsPilotingCamera() const
{
	return bCachedIsPilotingCamera;
}

void SCompositePanelLayerTree::OnPilotCameraToggled(bool bPilotCamera)
{
	if (bPilotCamera)
	{
		TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
		if (!SelectedItems.IsEmpty())
		{
			// If the active composite actor is not included in the currently selected items, don't try and pilot anything
			const bool bSelectionContainsActiveCompositeActor = SelectedItems.ContainsByPredicate([](const FCompositeActorTreeItemPtr& InTreeItem)
			{
				return InTreeItem.IsValid() && InTreeItem->HasValidCompositeActor() && InTreeItem->CompositeActor->GetIsActive();
			});

			if (!bSelectionContainsActiveCompositeActor)
			{
				return;
			}
		}

		AActor* CompositeCameraActor = GetActiveCompositeActorCamera();

		if (!IsValid(CompositeCameraActor))
		{
			return;
		}
		
		PilotCamera(CompositeCameraActor);
	}
	else
	{
		StopPilotingCamera();
	}
}

AActor* SCompositePanelLayerTree::GetActiveCompositeActorCamera() const
{
	TStrongObjectPtr<ACompositeActor> ActiveCompositeActor = nullptr;
	const FCompositeActorTreeItemPtr* ActiveTreeItem = CompositeActorTreeItems.FindByPredicate([](const FCompositeActorTreeItemPtr& InTreeItem)
	{
		return InTreeItem.IsValid() && InTreeItem->HasValidCompositeActor() && InTreeItem->CompositeActor->GetIsActive();
	});
	
	if (ActiveTreeItem)
	{
		ActiveCompositeActor = (*ActiveTreeItem)->CompositeActor.Pin();
	}

	if (ActiveCompositeActor.IsValid())
	{
		return ActiveCompositeActor->GetCameraActor().Get();
	}

	return nullptr;
}

void SCompositePanelLayerTree::PilotCamera(AActor* InCameraActorToPilot)
{
	if (ULevelEditorSubsystem* LevelEditorSubsystem = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>())
	{
		FLevelEditorModule& LevelEditorModule = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor");
		TSharedPtr<SLevelViewport> ActiveLevelViewport = nullptr;
		TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule.GetFirstLevelEditor();
		if (LevelEditor.IsValid())
		{
			ActiveLevelViewport = LevelEditor->GetActiveViewportInterface();
		}

		// The subsystem currently has no method for capturing the view transform, so we extract it ourselves for now.
		if (ActiveLevelViewport.IsValid())
		{
			FLevelEditorViewportClient& Client = ActiveLevelViewport->GetLevelViewportClient();
			CachedPerspectiveCameraTransform = Client.GetViewTransform();
			CachedViewFOV = Client.ViewFOV;
		}

		LevelEditorSubsystem->PilotLevelActor(InCameraActorToPilot);
		LevelEditorSubsystem->SetExactCameraView(true);
	}
}

void SCompositePanelLayerTree::StopPilotingCamera()
{
	if (ULevelEditorSubsystem* LevelEditorSubsystem = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>())
	{
		// Early abort if the level editor is not actively piloting anything
		if (!LevelEditorSubsystem->GetPilotLevelActor())
		{
			return;
		}
		
		LevelEditorSubsystem->EjectPilotLevelActor();

		FLevelEditorModule& LevelEditorModule = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor");
		TSharedPtr<SLevelViewport> ActiveLevelViewport = nullptr;
		TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule.GetFirstLevelEditor();
		if (LevelEditor.IsValid())
		{
			ActiveLevelViewport = LevelEditor->GetActiveViewportInterface();
		}
		
		if (ActiveLevelViewport.IsValid())
		{
			// Restore the previously cached view transform
			FLevelEditorViewportClient& Client = ActiveLevelViewport->GetLevelViewportClient();
			if (CachedPerspectiveCameraTransform.IsSet())
			{
				Client.SetViewLocation(CachedPerspectiveCameraTransform.GetValue().GetLocation());
				Client.SetViewRotation(CachedPerspectiveCameraTransform.GetValue().GetRotation());
			}

			if(CachedViewFOV.IsSet())
			{
				Client.ViewFOV = CachedViewFOV.GetValue();
			}
		}
	}
}

void SCompositePanelLayerTree::VerifyActiveCompositeActorPiloting()
{
	if (bCachedIsPilotingCamera)
	{
		// Check that the active composite actor's camera is still the one being piloted, and if it isn't, stop piloting
		bool bIsStillPilotingCamera = false;
		AActor* CompositeCameraActor = GetActiveCompositeActorCamera();
		if (IsValid(CompositeCameraActor))
		{
			if (ULevelEditorSubsystem* LevelEditorSubsystem = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>())
			{
				bIsStillPilotingCamera = CompositeCameraActor == LevelEditorSubsystem->GetPilotLevelActor();
			}
		}

		if (!bIsStillPilotingCamera)
		{
			StopPilotingCamera();
		}
	}
}

ECheckBoxState SCompositePanelLayerTree::GetGlobalActiveCheckState() const
{
	bool bAnyEnabled = false;
	
	for (const FCompositeActorTreeItemPtr& TreeItem : FilteredCompositeActorTreeItems)
	{
		if (!TreeItem.IsValid() || !TreeItem->HasValidCompositeActor() || TreeItem->HasValidCompositeLayer())
		{
			continue;
		}

		if (TreeItem->CompositeActor->GetIsActive())
		{
			bAnyEnabled = true;
		}
	}

	return bAnyEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SCompositePanelLayerTree::OnGlobalActiveCheckStateChanged(ECheckBoxState CheckBoxState)
{
	if (CheckBoxState == ECheckBoxState::Checked)
	{
		bool bActivated = false;
		for (const FCompositeActorTreeItemPtr& TreeItem : FilteredCompositeActorTreeItems)
		{
			if (!TreeItem.IsValid() || !TreeItem->HasValidCompositeActor() || TreeItem->HasValidCompositeLayer())
			{
				continue;
			}

			TStrongObjectPtr<ACompositeActor> CompositeActor = TreeItem->CompositeActor.Pin();
			if (CompositeActor.Get() == LastActiveActor.Get())
			{
				if (CompositeActor->IsInVPRole())
				{
					CompositeActor->SetIsActive(true);
					OnCompositeActorActivated(CompositeActor);
					bActivated = true;
				}
			}
		}

		// If no match was found, we simply activate the first actor
		if (!bActivated)
		{
			for (const FCompositeActorTreeItemPtr& TreeItem : FilteredCompositeActorTreeItems)
			{
				if (!TreeItem.IsValid() || !TreeItem->HasValidCompositeActor() || TreeItem->HasValidCompositeLayer())
				{
					continue;
				}

				TStrongObjectPtr<ACompositeActor> CompositeActor = TreeItem->CompositeActor.Pin();
				if (CompositeActor->IsInVPRole())
				{
					CompositeActor->SetIsActive(true);
					OnCompositeActorActivated(CompositeActor);
					break;
				}
			}
		}
	}
	else
	{
		for (const FCompositeActorTreeItemPtr& TreeItem : FilteredCompositeActorTreeItems)
		{
			if (!TreeItem.IsValid() || !TreeItem->HasValidCompositeActor() || TreeItem->HasValidCompositeLayer())
			{
				continue;
			}

			if (TreeItem->CompositeActor->GetIsActive())
			{
				LastActiveActor = TreeItem->CompositeActor;
			}

			TreeItem->CompositeActor->SetIsActive(false);
			OnCompositeActorActivated(nullptr);
		}
	}
}

ECheckBoxState SCompositePanelLayerTree::GetGlobalEnabledCheckState() const
{
	bool bAnyEnabled = false;
	bool bAnyDisabled = false;
	for (const FCompositeActorTreeItemPtr& TreeItem : FilteredCompositeActorTreeItems)
	{
		if (!TreeItem.IsValid() || !TreeItem->HasValidCompositeActor())
		{
			continue;
		}

		// Visible parents may only provide context for a matching descendant.
		if (!Toolbar.IsValid() || Toolbar->ItemPassesFilters(TreeItem))
		{
			bAnyEnabled |= TreeItem->CompositeActor->GetIsEnabled();
			bAnyDisabled |= !TreeItem->CompositeActor->GetIsEnabled();
		}

		for (const FCompositeActorTreeItemPtr& ChildTreeItem : TreeItem->Children)
		{
			if (!ChildTreeItem.IsValid() ||
				!ChildTreeItem->HasValidCompositeLayer() ||
				ChildTreeItem->bFilteredOut)
			{
				continue;
			}

			if (UCompositeLayerBase* CompositeLayer = ChildTreeItem->GetCompositeLayer())
			{
				for (const FCompositeActorTreeItemPtr& PassItem : ChildTreeItem->Children)
				{
					if (!PassItem->bFilteredOut && PassItem->HasValidCompositePass())
					{
						bAnyEnabled |= PassItem->GetCompositePass()->GetIsEnabled();
						bAnyDisabled |= !PassItem->GetCompositePass()->GetIsEnabled();
					}
				}
				if (!Toolbar.IsValid() || Toolbar->ItemPassesFilters(ChildTreeItem))
				{
					bAnyEnabled |= CompositeLayer->GetIsEnabled();
					bAnyDisabled |= !CompositeLayer->GetIsEnabled();
				}
			}
		}
	}

	if (bAnyEnabled)
	{
		return bAnyDisabled ? ECheckBoxState::Undetermined : ECheckBoxState::Checked;
	}
	else
	{
		return bAnyDisabled ? ECheckBoxState::Unchecked : ECheckBoxState::Undetermined;
	}
}

void SCompositePanelLayerTree::OnGlobalEnabledCheckStateChanged(ECheckBoxState CheckBoxState)
{
	TSharedPtr<FScopedTransaction> GlobalSetEnabledTransaction = nullptr;
	
	for (const FCompositeActorTreeItemPtr& TreeItem : FilteredCompositeActorTreeItems)
	{
		if (!TreeItem.IsValid() || !TreeItem->HasValidCompositeActor())
		{
			continue;
		}

		if (!GlobalSetEnabledTransaction.IsValid())
		{
			GlobalSetEnabledTransaction = MakeShared<FScopedTransaction>(LOCTEXT("GlobalSetEnabledTransaction", "Set Enabled"));
		}

		if (!Toolbar.IsValid() || Toolbar->ItemPassesFilters(TreeItem))
		{
			TreeItem->CompositeActor->Modify();
			TreeItem->CompositeActor->SetIsEnabled(CheckBoxState == ECheckBoxState::Checked);
		}
		
		for (const FCompositeActorTreeItemPtr& ChildTreeItem : TreeItem->Children)
		{
			if (!ChildTreeItem.IsValid() ||
				!ChildTreeItem->HasValidCompositeLayer() ||
				ChildTreeItem->bFilteredOut)
			{
				continue;
			}

			if (UCompositeLayerBase* CompositeLayer = ChildTreeItem->GetCompositeLayer())
			{
				if (!Toolbar.IsValid() || Toolbar->ItemPassesFilters(ChildTreeItem))
				{
					CompositeLayer->Modify();
					CompositeLayer->SetIsEnabled(CheckBoxState == ECheckBoxState::Checked);
				}
				for (const FCompositeActorTreeItemPtr& PassItem : ChildTreeItem->Children)
				{
					if (!PassItem->bFilteredOut && PassItem->HasValidCompositePass())
					{
						PassItem->GetCompositePass()->Modify();
						PassItem->GetCompositePass()->SetIsEnabled(CheckBoxState == ECheckBoxState::Checked);
					}
				}
			}
		}
	}
}

void SCompositePanelLayerTree::OnLayerSelectionChanged(FCompositeActorTreeItemPtr InTreeItem, ESelectInfo::Type SelectInfo)
{
	if (bSilenceSelectionChanges)
	{
		return;
	}

	// Shift-click range selection doesn't check whether rows are selectable, so drop any separator rows it picked up
	if (TreeView.IsValid())
	{
		TGuardValue<bool> SilenceSelectionChangesGuard(bSilenceSelectionChanges, true);
		for (const FCompositeActorTreeItemPtr& SelectedItem : TreeView->GetSelectedItems())
		{
			if (SelectedItem.IsValid() && SelectedItem->IsPassListHeaderItem())
			{
				TreeView->SetItemSelection(SelectedItem, false);
			}
		}
	}

	// Pass rows and actor/layer rows are mutually exclusive in the selection so the details panel only ever shows one
	// kind of object. SelectObjects enforces this for its own (silenced) selection; this covers clicks and any other change
	// Slate can report a row that was already selected rather than the one just clicked. Use the reported row when the click
	// added it (a range click adds several); otherwise find a row the click added by comparing with the last selection.
	FCompositeActorTreeItemPtr AddedItem = InTreeItem.IsValid() && !InTreeItem->IsPassListHeaderItem() ? InTreeItem : nullptr;
	const FCompositeActorTreeItemPtr PressedItem = LastPressedItem.Pin();
	if (SelectInfo == ESelectInfo::OnMouseClick && PressedItem.IsValid() && TreeView.IsValid() && TreeView->IsItemSelected(PressedItem))
	{
		// For a click, including the end of a Shift-click range, the clicked row is the one the mouse went down on
		AddedItem = PressedItem;
	}
	else if (TreeView.IsValid() && (!AddedItem.IsValid() || PreviousSelection.Contains(AddedItem)))
	{
		for (const FCompositeActorTreeItemPtr& SelectedItem : TreeView->GetSelectedItems())
		{
			if (SelectedItem.IsValid() && !PreviousSelection.Contains(SelectedItem))
			{
				AddedItem = SelectedItem;
				break;
			}
		}
	}

	if (AddedItem.IsValid() && TreeView.IsValid())
	{
		const bool bClickedPassItem = AddedItem->IsPassItem();

		TGuardValue<bool> SilenceSelectionChangesGuard(bSilenceSelectionChanges, true);
		for (const FCompositeActorTreeItemPtr& SelectedItem : TreeView->GetSelectedItems())
		{
			if (SelectedItem.IsValid() && SelectedItem->IsPassItem() != bClickedPassItem)
			{
				TreeView->SetItemSelection(SelectedItem, false);
			}
		}
	}

	InvokeLayerSelectionChanged();
}

void SCompositePanelLayerTree::InvokeLayerSelectionChanged()
{
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	PreviousSelection = TSet<FCompositeActorTreeItemPtr>(SelectedItems);

	TArray<UObject*> SelectedLayers;
	SelectedLayers.Reserve(SelectedItems.Num());

	for (const FCompositeActorTreeItemPtr& Item : SelectedItems)
	{
		if (!Item->HasValidCompositeActor())
		{
			continue;
		}

		if (Item->IsPassItem())
		{
			if (UCompositePassBase* CompositePass = Item->GetCompositePass())
			{
				SelectedLayers.Add(CompositePass);
			}
		}
		else if (Item->LayerIndex == INDEX_NONE)
		{
			SelectedLayers.Add(Item->CompositeActor.Get());
		}
		else if (Item->HasValidCompositeLayer())
		{
			if (UCompositeLayerBase* CompositeLayer = Item->GetCompositeLayer())
			{
				SelectedLayers.Add(CompositeLayer);
			}
		}
	}

	OnSelectionChanged.ExecuteIfBound(SelectedLayers);
}

void SCompositePanelLayerTree::OnFilterChanged()
{
	FilteredCompositeActorTreeItems.Empty();
	
	for (FCompositeActorTreeItemPtr& TreeItem : CompositeActorTreeItems)
	{
		TreeItem->bFilteredOut = Toolbar.IsValid() ? !Toolbar->ItemPassesFilters(TreeItem) : false;

		bool bChildLayerPassesFilter = false;
		for (FCompositeActorTreeItemPtr& ChildTreeItem : TreeItem->Children)
		{
			ChildTreeItem->bFilteredOut = Toolbar.IsValid() ? !Toolbar->ItemPassesFilters(ChildTreeItem) : false;

			bool bAnyPassPassesFilter = false;
			for (FCompositeActorTreeItemPtr& PassTreeItem : ChildTreeItem->Children)
			{
				if (PassTreeItem->IsPassListHeaderItem())
				{
					continue;
				}
				PassTreeItem->bFilteredOut = Toolbar.IsValid() ? !Toolbar->ItemPassesFilters(PassTreeItem) : false;
				if (!PassTreeItem->bFilteredOut)
				{
					bAnyPassPassesFilter = true;
				}
			}

			// Keep the layer visible when one of its passes matches the filter so the actor -> layer -> pass chain stays intact
			if (bAnyPassPassesFilter)
			{
				ChildTreeItem->bFilteredOut = false;
			}

			// The headers show whenever their plate does
			for (FCompositeActorTreeItemPtr& PassTreeItem : ChildTreeItem->Children)
			{
				if (PassTreeItem->IsPassListHeaderItem()) { PassTreeItem->bFilteredOut = ChildTreeItem->bFilteredOut; }
			}

			if (!ChildTreeItem->bFilteredOut)
			{
				bChildLayerPassesFilter = true;
			}
		}

		if (!TreeItem->bFilteredOut || bChildLayerPassesFilter)
		{
			FilteredCompositeActorTreeItems.Add(TreeItem);
		}
	}
	
	RefreshAndExpandTreeView();
}

FText SCompositePanelLayerTree::GetFilterStatusText() const
{
	const int32 NumActors = CompositeActorTreeItems.Num();
	const int32 NumFiltered = FilteredCompositeActorTreeItems.Num();

	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	const int32 NumSelected = SelectedItems.Num();
	
	const FText ActorLabel = NumActors > 1 ? LOCTEXT("ActorPlural", "Composite Actors") : LOCTEXT("ActorSingular", "Composite Actor");
	if (NumActors > 0 && NumActors == NumFiltered)
	{
		if (NumSelected > 0)
		{
			return FText::Format(LOCTEXT("NumActorsAndSelectedTextFormat", "{0} {1}, {2} Selected"), FText::AsNumber(NumActors), ActorLabel, FText::AsNumber(NumSelected));
		}
		else
		{
			return FText::Format(LOCTEXT("NumActorsTextFormat", "{0} {1}"), FText::AsNumber(NumActors), ActorLabel);
		}
	}
	else if (NumFiltered > 0)
	{
		if (NumSelected > 0)
		{
			return FText::Format(LOCTEXT("NumActorsWithFilteredAndSelectedTextFormat", "Showing {0} of {1} {2}, {3} Selected"),
				FText::AsNumber(NumFiltered),
				FText::AsNumber(NumActors),
				ActorLabel,
				FText::AsNumber(NumSelected));
		}
		else
		{
			return FText::Format(LOCTEXT("NumActorsWithFilteredTextFormat", "Showing {0} of {1} {2}"),
				FText::AsNumber(NumFiltered),
				FText::AsNumber(NumActors),
				ActorLabel);
		}
	}
	else
	{
		if (NumActors > 0)
		{
			return FText::Format(LOCTEXT("NoMatchingActorsTextFormat", "No matching actors or layers ({0} {1})"), FText::AsNumber(NumActors), ActorLabel);
		}
		else
		{
			return LOCTEXT("NoActorsFoundLabel", "0 Composite Actors");
		}
	}
}

FSlateColor SCompositePanelLayerTree::GetFilterStatusTextColor() const
{
	const int32 NumActors = CompositeActorTreeItems.Num();
	const int32 NumFiltered = FilteredCompositeActorTreeItems.Num();
	
	if (NumActors > 0 && NumFiltered == 0)
	{
		return FAppStyle::Get().GetSlateColor("Colors.AccentRed");
	}
	
	return FSlateColor::UseForeground();
}

TSharedPtr<SWidget> SCompositePanelLayerTree::CreateTreeContextMenu()
{
	if (!TreeView.IsValid())
	{
		return SNullWidget::NullWidget;
	}
	
	const int32 NumItems = TreeView->GetNumItemsSelected();
	if (NumItems >= 1)
	{
		constexpr bool bShouldCloseWindowAfterMenuSelection = true;
		FMenuBuilder MenuBuilder(bShouldCloseWindowAfterMenuSelection, CommandList);

		// Offer adding a pass when a single layer or pass row is selected; new passes insert after the anchor pass or at the end of the layer
		TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView->GetSelectedItems();
		if (SelectedItems.Num() == 1 && SelectedItems[0].IsValid() && SelectedItems[0]->GetCompositeLayer())
		{
			MenuBuilder.AddSubMenu(
				LOCTEXT("AddPassSubMenuLabel", "Add Pass"),
				LOCTEXT("AddPassContextMenuToolTip", "Add a new pass to this layer"),
				FNewMenuDelegate::CreateSP(this, &SCompositePanelLayerTree::FillAddPassSubMenu, SelectedItems[0]),
				false,
				FSlateIcon(FAppStyle::Get().GetStyleSetName(), "Icons.Plus"));

			MenuBuilder.AddSeparator();
		}
		else if (SelectedItems.Num() == 1 && SelectedItems[0].IsValid() && SelectedItems[0]->IsActorItem() && CanAddLayer())
		{
			// Same layer list as the toolbar's Add menu; new layers go to the top of the actor's layers
			MenuBuilder.AddSubMenu(
				LOCTEXT("AddLayerSubMenuLabel", "Add Layer"),
				LOCTEXT("AddLayerContextMenuToolTip", "Add a new layer to this composite actor"),
				FNewMenuDelegate::CreateSP(this, &SCompositePanelLayerTree::FillAddLayerSubMenu),
				false,
				FSlateIcon(FAppStyle::Get().GetStyleSetName(), "Icons.Plus"));

			MenuBuilder.AddSeparator();
		}

		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Copy);
		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Cut);
		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Paste);
		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Duplicate);
		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Delete);
		MenuBuilder.AddMenuEntry(FGenericCommands::Get().Rename);

		MenuBuilder.AddSeparator();

		MenuBuilder.AddMenuEntry(FCompositeEditorCommands::Get().Enable);
		
		return MenuBuilder.MakeWidget();
	}

	return SNullWidget::NullWidget;
}

void SCompositePanelLayerTree::AddCompositeActor()
{
	ACompositeActor* AddedActor = UCompositeEditorLibrary::CreateDefaultCompositeActor();
	if (AddedActor)
	{
		if (GEditor)
		{
			GEditor->SelectNone(true, true);
			GEditor->SelectActor(AddedActor, true, true);
		}

		RefreshAndExpandTreeView();
		
		FCompositeActorTreeItemPtr* TreeItem = CompositeActorTreeItems.FindByPredicate([AddedActor](const FCompositeActorTreeItemPtr& InTreeItem)
		{
			return InTreeItem.IsValid() && InTreeItem->CompositeActor == AddedActor;
		});

		if (TreeItem && TreeView.IsValid())
		{
			TreeView->SetSelection(*TreeItem);
		}
	}
}

void SCompositePanelLayerTree::OnLayerAdded(const UClass* InLayerClass)
{
	TWeakObjectPtr<ACompositeActor> CompositeActorWeak = nullptr;
	int32 NewLayerIndex = 0;

	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	if (!SelectedItems.IsEmpty() && SelectedItems[0].IsValid())
	{
		CompositeActorWeak = SelectedItems[0]->CompositeActor;
		NewLayerIndex = SelectedItems[0]->LayerIndex + 1;
	}
	else if (CompositeActorTreeItems.Num() == 1)
	{
		CompositeActorWeak = CompositeActorTreeItems[0]->CompositeActor;
	}

	TStrongObjectPtr<ACompositeActor> CompositeActor = CompositeActorWeak.Pin();
	
	if (!CompositeActor.IsValid())
	{
		return;
	}

	if (UCompositeEditorLibrary::AddLayer(
		CompositeActor.Get(), TSubclassOf<UCompositeLayerBase>(const_cast<UClass*>(InLayerClass)), NewLayerIndex))
	{
		RefreshCompositeActorLayers(CompositeActor.Get());
	}
}

SCompositePanelLayerTree::FCompositeActorTreeItemPtr SCompositePanelLayerTree::ResolvePassDropTarget(const FCompositeActorTreeItemPtr& InItem, bool bInShowsChildren)
{
	// A drop on a layer row lands just below it. On an expanded plate with pass list headers that's above the Layer Passes
	// header, so the drop goes to the top of the layer passes, where the drop indicator shows it.
	const bool bShowsPassListHeaders = bInShowsChildren && InItem.IsValid() && InItem->IsLayerItem()
		&& InItem->Children.ContainsByPredicate([](const FCompositeActorTreeItemPtr& Child) { return Child.IsValid() && Child->IsPassListHeaderItem(); });
	if (bShowsPassListHeaders)
	{
		FCompositeActorTreeItemPtr Target = MakeShared<FCompositeActorTreeItem>(*InItem);
		Target->Children.Empty();
		Target->bMediaPass = false;
		return Target;
	}

	return ResolveDefaultPassListTarget(InItem);
}

SCompositePanelLayerTree::FCompositeActorTreeItemPtr SCompositePanelLayerTree::ResolveDefaultPassListTarget(const FCompositeActorTreeItemPtr& InItem)
{
	if (!InItem.IsValid() || !InItem->IsLayerItem() || !Cast<UCompositeLayerPlate>(InItem->GetCompositeLayer()))
	{
		return InItem;
	}

	// Media and layer pass lists accept the same pass classes, so plates pick the list from the user's setting
	FCompositeActorTreeItemPtr Target = MakeShared<FCompositeActorTreeItem>(*InItem);
	Target->Children.Empty();
	Target->bMediaPass = GetDefault<UCompositeEditorPanelSettings>()->bAddPlatePassesToMediaPasses;
	return Target;
}

void SCompositePanelLayerTree::FillAddLayerSubMenu(FMenuBuilder& InMenuBuilder)
{
	TWeakPtr<SCompositePanelLayerTree> WeakTree = SharedThis(this);
	CompositePanelLayerTree::FillAddLayerTypeEntries(InMenuBuilder,
		[WeakTree](const UClass* InLayerType)
		{
			if (TSharedPtr<SCompositePanelLayerTree> Tree = WeakTree.Pin()) { Tree->OnLayerAdded(InLayerType); }
		},
		[WeakTree]
		{
			TSharedPtr<SCompositePanelLayerTree> Tree = WeakTree.Pin();
			return Tree.IsValid() && Tree->CanAddLayer();
		});
}

void SCompositePanelLayerTree::FillAddPassSubMenu(FMenuBuilder& InMenuBuilder, FCompositeActorTreeItemPtr InAnchorItem)
{
	FillPassTypeMenu(InMenuBuilder, ResolveDefaultPassListTarget(InAnchorItem));
	FillPlatePassListSection(InMenuBuilder, InAnchorItem);
}

void SCompositePanelLayerTree::FillPlatePassListSection(FMenuBuilder& InMenuBuilder, FCompositeActorTreeItemPtr InAnchorItem)
{
	// Only a plate row uses the setting; a pass row adds after itself, in its own list
	if (!InAnchorItem.IsValid() || !InAnchorItem->IsLayerItem() || !Cast<UCompositeLayerPlate>(InAnchorItem->GetCompositeLayer()))
	{
		return;
	}

	InMenuBuilder.BeginSection("PlatePassList", LOCTEXT("PlatePassListSection", "Add Passes To Plate Layer"));
	{
		auto AddListChoice = [&InMenuBuilder](bool bInMediaPasses, const FText& InLabel, const FText& InToolTip)
		{
			InMenuBuilder.AddMenuEntry(InLabel, InToolTip, FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateLambda([bInMediaPasses]
					{
						UCompositeEditorPanelSettings* Settings = GetMutableDefault<UCompositeEditorPanelSettings>();
						Settings->bAddPlatePassesToMediaPasses = bInMediaPasses;
						Settings->SaveConfig();
					}),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([bInMediaPasses]
					{
						return GetDefault<UCompositeEditorPanelSettings>()->bAddPlatePassesToMediaPasses == bInMediaPasses;
					})),
				NAME_None, EUserInterfaceActionType::RadioButton);
		};

		AddListChoice(true, LOCTEXT("PlatePassListMedia", "Media Passes"),
			LOCTEXT("PlatePassListMediaToolTip", "Passes added or dropped onto a plate row go to its media passes"));
		AddListChoice(false, LOCTEXT("PlatePassListLayer", "Layer Passes"),
			LOCTEXT("PlatePassListLayerToolTip", "Passes added or dropped onto a plate row go to its layer passes"));
	}
	InMenuBuilder.EndSection();
}

void SCompositePanelLayerTree::FillToolbarAddPassMenu(FMenuBuilder& InMenuBuilder)
{
	if (FCompositeActorTreeItemPtr Target = GetAddPassTargetItem())
	{
		InMenuBuilder.BeginSection("Pass", LOCTEXT("AddPassSectionLabel", "Pass"));
		FillPassTypeMenu(InMenuBuilder, ResolveDefaultPassListTarget(Target));
		InMenuBuilder.EndSection();

		FillPlatePassListSection(InMenuBuilder, Target);
	}
}

void SCompositePanelLayerTree::FillPassTypeMenu(FMenuBuilder& InMenuBuilder, FCompositeActorTreeItemPtr InAnchorItem)
{
	Composite::PassMenuUtils::BuildAddPassMenu(
		InMenuBuilder,
		Composite::PassMenuUtils::FOnFilterPassClass::CreateSP(this, &SCompositePanelLayerTree::ShouldFilterNewPassType, InAnchorItem),
		Composite::PassMenuUtils::FOnPassClassPicked::CreateSP(this, &SCompositePanelLayerTree::AddPassToLayer, InAnchorItem));
}

bool SCompositePanelLayerTree::ShouldFilterNewPassType(const UClass* InPassType, FCompositeActorTreeItemPtr InAnchorItem) const
{
	UCompositeLayerBase* TargetLayer = InAnchorItem.IsValid() ? InAnchorItem->GetCompositeLayer() : nullptr;
	if (!TargetLayer || !IsValid(InPassType))
	{
		return true;
	}

	// Filter out Distortion passes as those are implicitly added when there is a lens file on the composite actor camera
	if (InPassType->IsChildOf<UCompositePassDistortion>())
	{
		return true;
	}

	TSharedPtr<ICompositePassListOwner> Owner = InAnchorItem->GetPassListOwner();
	return !Owner.IsValid() || !Owner->CanAddPass(InPassType, INDEX_NONE, INDEX_NONE);
}

void SCompositePanelLayerTree::AddPassToLayer(const UClass* InPassClass, FCompositeActorTreeItemPtr InAnchorItem)
{
	// A menu can outlive its layer's slot (e.g. the layer was deleted), so the row must still hold the layer.
	// A pass anchor must also still be at its index, since the new pass goes in after it
	const bool bAnchorIsCurrent = InAnchorItem.IsValid() && InAnchorItem->HasValidCompositeLayer()
		&& (!InAnchorItem->IsPassItem() || InAnchorItem->IsCurrentPassSlot());
	UCompositeLayerBase* TargetLayer = bAnchorIsCurrent ? InAnchorItem->GetCompositeLayer() : nullptr;
	if (!TargetLayer || !IsValid(InPassClass) || InPassClass->IsChildOf<UCompositeLayerBase>())
	{
		return;
	}

	// Insert after the anchor pass when one is given, otherwise append to the end of the layer's pass list
	TSharedPtr<ICompositePassListOwner> Owner = InAnchorItem->GetPassListOwner();
	if (!Owner.IsValid()) { return; }
	ICompositePassListOwner& PassListOwner = *Owner;
	const int32 InsertIndex = InAnchorItem->IsPassItem() ? InAnchorItem->PassIndex + 1 : PassListOwner.GetPassesForGroup(INDEX_NONE).Num();
	if (!PassListOwner.CanAddPass(InPassClass, INDEX_NONE, InsertIndex))
	{
		return;
	}

	FScopedTransaction AddPassTransaction(LOCTEXT("AddPassTransaction", "Add Pass"));
	const int32 NewPassIndex = PassListOwner.AddPass(InPassClass, INDEX_NONE, InsertIndex);

	if (UCompositePassBase* NewPass = PassListOwner.GetPass(INDEX_NONE, NewPassIndex))
	{
		// Auto-increment display name if a sibling of the same type already exists
		const FString UniqueName = UCompositePassBase::MakeUniqueDisplayName(NewPass->GetDisplayName(), MakeArrayView(PassListOwner.GetPassesForGroup(INDEX_NONE)), NewPass);
		NewPass->SetDisplayName(UniqueName);

		Composite::Analytics::RecordPassAdded(*NewPass);
	}

	RefreshCompositeActorLayers(InAnchorItem->CompositeActor.Get());

	if (TreeView.IsValid())
	{
		TreeView->ClearSelection();
	}

	SelectCompositeLayerPasses(TargetLayer, { NewPassIndex }, InAnchorItem->bMediaPass);
}

SCompositePanelLayerTree::FCompositeActorTreeItemPtr SCompositePanelLayerTree::GetAddPassTargetItem() const
{
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	if (!SelectedItems.IsEmpty() && SelectedItems[0].IsValid() && SelectedItems[0]->GetCompositeLayer())
	{
		return SelectedItems[0];
	}

	return nullptr;
}

UCompositeLayerBase* SCompositePanelLayerTree::GetAddPassTargetLayer() const
{
	FCompositeActorTreeItemPtr TargetItem = GetAddPassTargetItem();
	return TargetItem.IsValid() ? TargetItem->GetCompositeLayer() : nullptr;
}

bool SCompositePanelLayerTree::CanAddPassFromToolbar() const
{
	return GetAddPassTargetLayer() != nullptr;
}





void SCompositePanelLayerTree::OnCompositeActorActivated(const TStrongObjectPtr<ACompositeActor>& CompositeActor)
{
	if (!CompositeActor.IsValid())
	{
		StopPilotingCamera();
		return;
	}

	// Keep last active actor up-to-date
	LastActiveActor = CompositeActor.Get();

	AActor* CompositeCameraActor = CompositeActor->GetCameraActor().Get();

	if (!IsValid(CompositeCameraActor))
	{
		StopPilotingCamera();
		return;
	}
	
	if (ULevelEditorSubsystem* LevelEditorSubsystem = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>())
	{
		if (CompositeCameraActor != LevelEditorSubsystem->GetPilotLevelActor())
		{
			StopPilotingCamera();
		}
	}
}

FReply SCompositePanelLayerTree::OnLayerSoloToggled(const FCompositeActorTreeItemPtr& InLayerTreeItem)
{
	if (!InLayerTreeItem.IsValid() ||
		InLayerTreeItem->IsPassItem() ||
		!InLayerTreeItem->HasValidCompositeLayer())
	{
		return FReply::Unhandled();
	}

	TStrongObjectPtr<ACompositeActor> CompositeActor = InLayerTreeItem->CompositeActor.Pin();
	if (!CompositeActor.IsValid())
	{
		return FReply::Unhandled();
	}
	
	UCompositeLayerBase* CompositeLayer = InLayerTreeItem->GetCompositeLayer();

	if (!CompositeLayer)
	{
		return FReply::Unhandled();
	}
	
	FScopedTransaction SoloLayerTransaction(LOCTEXT("SoloLayerTransaction", "Solo Layer"));
	CompositeActor->Modify();

	// Route through the property system so notifications fire; sibling un-solo happens in PostEditChangeProperty.
	FProperty* SoloProperty = FindFProperty<FProperty>(UCompositeLayerBase::StaticClass(), GET_MEMBER_NAME_CHECKED(UCompositeLayerBase, bIsSolo));
	CompositeLayer->PreEditChange(SoloProperty);
	CompositeLayer->bIsSolo = !CompositeLayer->bIsSolo;
	FPropertyChangedEvent SoloChangedEvent(SoloProperty, EPropertyChangeType::ValueSet);
	CompositeLayer->PostEditChangeProperty(SoloChangedEvent);

	// IDetailsView caches CanEditChange at build time; force a refresh so Operation greys out without requiring re-selection.
	OnLayerStateChanged.ExecuteIfBound();

	return FReply::Handled();
}

void SCompositePanelLayerTree::OnLayerMoved(const FCompositeActorTreeItemPtr& InTreeItem, int32 InDestIndex)
{
	if (!InTreeItem.IsValid() ||
		InTreeItem->IsPassItem() ||
		!InTreeItem->HasValidCompositeActor() ||
		!InTreeItem->HasValidCompositeLayer())
	{
		return;
	}
	
	TStrongObjectPtr<ACompositeActor> CompositeActor = InTreeItem->CompositeActor.Pin();
	if (!CompositeActor.IsValid())
	{
		return;
	}
	
	UCompositeLayerBase* CompositeLayer = InTreeItem->GetCompositeLayer();
	
	if (!CompositeLayer || !CompositeActor->CompositeLayers.IsValidIndex(InDestIndex))
	{
		return;
	}
	
	UCompositeEditorLibrary::MoveLayer(CompositeActor.Get(), CompositeLayer, InDestIndex);

	RefreshCompositeActorLayers(CompositeActor.Get());
}

bool SCompositePanelLayerTree::IsCrossLayerMoveBlocked(const UCompositePassBase* InPass, const UCompositeLayerBase* InTargetLayer)
{
	if (!InPass || !InTargetLayer || InPass->GetOuter() == InTargetLayer)
	{
		return false;
	}

	// Undo and redo resolve a default subobject, or anything under one (e.g. a Blueprint-defined layer's passes), by its path,
	// which a move to another layer changes, whether the pass leaves such a layer or joins one. Such passes can be reordered in
	// their own list but not moved between layers.
	auto IsUnderDefaultSubobject = [](const UObject* InObject)
	{
		for (const UObject* Outer = InObject; Outer; Outer = Outer->GetOuter())
		{
			if (Outer->HasAnyFlags(RF_DefaultSubObject))
			{
				return true;
			}
		}
		return false;
	};
	return IsUnderDefaultSubobject(InPass) || IsUnderDefaultSubobject(InTargetLayer);
}

void SCompositePanelLayerTree::OnPassesMoved(const TArray<FCompositeActorTreeItemPtr>& InTreeItems, const FCompositeActorTreeItemPtr& InTargetItem, int32 InDestIndex)
{
	if (!InTargetItem.IsValid() || !InTargetItem->HasValidCompositeLayer())
	{
		return;
	}

	TSharedPtr<ICompositePassListOwner> TargetOwner = InTargetItem->GetPassListOwner();
	UCompositeLayerBase* TargetLayer = InTargetItem->GetCompositeLayer();
	FProperty* TargetProperty = InTargetItem->GetPassListProperty();
	if (!TargetOwner.IsValid() || !TargetProperty)
	{
		return;
	}

	// Moved passes keep their tree order (layer order, layer passes before media passes, then pass index),
	// whatever order the items were given in
	TArray<FCompositeActorTreeItemPtr> Items;
	for (const FCompositeActorTreeItemPtr& ActorItem : CompositeActorTreeItems)
	{
		for (const FCompositeActorTreeItemPtr& LayerItem : ActorItem->Children)
		{
			for (const FCompositeActorTreeItemPtr& PassItem : LayerItem->Children)
			{
				// A pass shown on two rows (its layer is in two slots) moves once
				if (InTreeItems.Contains(PassItem) && PassItem->HasValidCompositePass() && PassItem->GetPassListProperty()
					&& !Items.ContainsByPredicate([&PassItem](const FCompositeActorTreeItemPtr& Item) { return Item->GetCompositePass() == PassItem->GetCompositePass(); }))
				{
					Items.Add(PassItem);
				}
			}
		}
	}

	if (Items.IsEmpty())
	{
		return;
	}

	// A pass moving to another layer keeps its name when the target layer has it free, so its path changes as little as possible
	auto GetMovedPassName = [TargetLayer](const UCompositePassBase* InPass)
	{
		return StaticFindObjectFast(nullptr, TargetLayer, InPass->GetFName())
			? MakeUniqueObjectName(TargetLayer, InPass->GetClass(), InPass->GetFName())
			: InPass->GetFName();
	};

	auto IsInTargetList = [TargetLayer, TargetProperty](const FCompositeActorTreeItemPtr& Item)
	{
		return Item->GetCompositeLayer() == TargetLayer && Item->GetPassListProperty() == TargetProperty;
	};

	// Passes reordered within their own list are already there; only passes from other lists must be accepted by the target
	for (const FCompositeActorTreeItemPtr& Item : Items)
	{
		if (IsCrossLayerMoveBlocked(Item->GetCompositePass(), TargetLayer))
		{
			return;
		}
		if (!IsInTargetList(Item) && !TargetOwner->CanAddPass(Item->GetCompositePass()->GetClass(), INDEX_NONE, InDestIndex))
		{
			return;
		}
	}

	// InDestIndex is taken before removal, so step back over every dragged pass above it in the target list
	int32 DestIndex = InDestIndex;
	for (const FCompositeActorTreeItemPtr& Item : Items)
	{
		if (IsInTargetList(Item) && Item->PassIndex < InDestIndex)
		{
			--DestIndex;
		}
	}

	// Every pass list the move touches, with the indices removed from it. The target list always comes first.
	struct FTouchedPassList
	{
		UCompositeLayerBase* Layer = nullptr;
		FProperty* Property = nullptr;
		TSharedPtr<ICompositePassListOwner> Owner;
		TArray<int32> RemovedIndices;
	};
	TArray<FTouchedPassList> TouchedLists;
	TouchedLists.Add({ TargetLayer, TargetProperty, TargetOwner, {} });
	for (const FCompositeActorTreeItemPtr& Item : Items)
	{
		FTouchedPassList* List = TouchedLists.FindByPredicate([&Item](const FTouchedPassList& Candidate)
		{
			return Candidate.Layer == Item->GetCompositeLayer() && Candidate.Property == Item->GetPassListProperty();
		});
		if (!List)
		{
			List = &TouchedLists.Add_GetRef({ Item->GetCompositeLayer(), Item->GetPassListProperty(), Item->GetPassListOwner(), {} });
		}
		List->RemovedIndices.Add(Item->PassIndex);
	}

	TArray<UCompositePassBase*> Passes;
	for (const FCompositeActorTreeItemPtr& Item : Items)
	{
		// No REN_Test rename up front: passes accept any outer and GetMovedPassName picks a free name, and a test rename into
		// another package (e.g. a One File Per Actor actor) would already detach the pass from its linker
		Passes.Add(Item->GetCompositePass());
	}

	FScopedTransaction MovePassTransaction(Passes.Num() > 1
		? LOCTEXT("MovePassesTransaction", "Move Passes")
		: LOCTEXT("MovePassTransaction", "Move Pass"));

	// Record every list and pass before anything changes, so one undo restores lists, names and outers together
	for (const FTouchedPassList& List : TouchedLists)
	{
		List.Layer->Modify();
	}
	for (UCompositePassBase* Pass : Passes)
	{
		Pass->Modify();
	}

	// Known limitation, accepted: moving a pass to another layer changes its outer and so its object path, and existing Sequencer
	// bindings to the pass, which resolve through its owning layer, are not updated and stop resolving it.
	// Rename before removing the source references. Each name is made unique only after the previous pass
	// has moved, so passes moved together never take the same name in the target layer.
	for (UCompositePassBase* Pass : Passes)
	{
		if (Pass->GetOuter() != TargetLayer)
		{
			const FName TargetName = GetMovedPassName(Pass);
			Pass->Rename(*TargetName.ToString(), TargetLayer, REN_DontCreateRedirectors);
		}
	}

	for (const FTouchedPassList& List : TouchedLists)
	{
		List.Layer->PreEditChange(List.Property);
	}

	for (FTouchedPassList& List : TouchedLists)
	{
		TArray<TObjectPtr<UCompositePassBase>>& ListPasses = List.Owner->GetPassesForGroup(INDEX_NONE);
		List.RemovedIndices.Sort(TGreater<int32>());
		for (int32 PassIndex : List.RemovedIndices)
		{
			ListPasses.RemoveAt(PassIndex);
		}
	}

	TArray<TObjectPtr<UCompositePassBase>>& TargetPasses = TargetOwner->GetPassesForGroup(INDEX_NONE);
	const int32 InsertIndex = FMath::Clamp(DestIndex, 0, TargetPasses.Num());
	for (int32 Index = 0; Index < Passes.Num(); ++Index)
	{
		TargetPasses.Insert(Passes[Index], InsertIndex + Index);
	}

	// Passes from other lists must not repeat a display name already in the target list
	for (int32 Index = 0; Index < Passes.Num(); ++Index)
	{
		if (!IsInTargetList(Items[Index]))
		{
			Passes[Index]->SetDisplayName(UE::CompositeEditor::Private::MakeUniqueCopiedDisplayName(Passes[Index]->GetDisplayName(), MakeArrayView(TargetPasses), Passes[Index]));
		}
	}

	for (const FTouchedPassList& List : TouchedLists)
	{
		const bool bIsTarget = List.Layer == TargetLayer && List.Property == TargetProperty;
		const EPropertyChangeType::Type ChangeType = !bIsTarget ? EPropertyChangeType::ArrayRemove
			: (List.RemovedIndices.Num() == Passes.Num() ? EPropertyChangeType::ArrayMove : EPropertyChangeType::ArrayAdd);
		FPropertyChangedEvent ChangeEvent(List.Property, ChangeType);
		List.Layer->PostEditChangeProperty(ChangeEvent);
	}

	FillCompositeActorTree();
	RevealObjects(TArray<UObject*>(Passes));
}

void SCompositePanelLayerTree::OnActorAddedToLevel(AActor* Actor)
{
	if (Actor->IsA<ACompositeActor>())
	{
		FillCompositeActorTree();
	}
}

void SCompositePanelLayerTree::OnLevelActorListChanged()
{
	// Fires for any actor list change in the level, so keep the selection when the composite objects are still there
	FillCompositeActorTree(true);
}

void SCompositePanelLayerTree::OnActorRemovedFromLevel(AActor* Actor)
{
	if (Actor->IsA<ACompositeActor>())
	{
		FillCompositeActorTree(true);
		VerifyActiveCompositeActorPiloting();
	}
}

void SCompositePanelLayerTree::OnMapChange(uint32 MapFlags)
{
	FillCompositeActorTree();
}

void SCompositePanelLayerTree::OnNewCurrentLevel()
{
	FillCompositeActorTree();
}

void SCompositePanelLayerTree::OnLevelAdded(ULevel* InLevel, UWorld* InWorld)
{
	FillCompositeActorTree();
}

void SCompositePanelLayerTree::OnLevelRemoved(ULevel* InLevel, UWorld* InWorld)
{
	FillCompositeActorTree();
}

void SCompositePanelLayerTree::OnPostPIEStarted(bool bIsSimulating)
{
	// Only react when the user opted into reflecting the PIE world (Composite.Editor.ReflectPIEWorld).
	if (!CompositeEditorPanelWorld::IsReflectPIEWorldEnabled())
	{
		return;
	}

	constexpr bool bToPIE = true;
	RebuildForWorldTransition(bToPIE);
}

void SCompositePanelLayerTree::OnEndPIE(bool bIsSimulating)
{
	// Always rebuild back to the editor world on PIE end, even if the setting was toggled off mid-session,
	// so the tree never lingers on stale PIE actors.
	constexpr bool bToPIE = false;
	RebuildForWorldTransition(bToPIE);
}

void SCompositePanelLayerTree::RebuildForWorldTransition(bool bToPIE)
{
	// 1. Capture the currently-selected composite actors (actor-level only; sub-selection is allowed to reset).
	TArray<ACompositeActor*> PreviousActors;
	for (UObject* Object : GetSelectedObjects())
	{
		if (ACompositeActor* Actor = Cast<ACompositeActor>(Object))
		{
			PreviousActors.AddUnique(Actor);
		}
	}

	// 2. Rebuild the tree against the now-current resolver world. Do not preserve the tree's internal selection,
	//    since the underlying actor objects are changing worlds.
	constexpr bool bPreserveSelection = false;
	FillCompositeActorTree(bPreserveSelection);

	// 3. Remap the previously-selected actors to their counterpart in the new world and reselect them.
	SelectCompositeActors(CompositeEditorPanelWorld::RemapCompositeActors(PreviousActors, bToPIE));
}

void SCompositePanelLayerTree::OnObjectReplaced(const TMap<UObject*, UObject*>& Tuples)
{
	// Rows hold weak pointers to their actor, layer and pass, so rebuild when any of them is replaced (e.g. Blueprint reinstancing)
	bool bContainsCompositeObject = false;
	for (const FCompositeActorTreeItemPtr& ActorItem : CompositeActorTreeItems)
	{
		bContainsCompositeObject |= Tuples.Contains(ActorItem->CompositeActor.GetEvenIfUnreachable());
		for (const FCompositeActorTreeItemPtr& LayerItem : ActorItem->Children)
		{
			bContainsCompositeObject |= Tuples.Contains(LayerItem->Layer.GetEvenIfUnreachable());
			for (const FCompositeActorTreeItemPtr& PassItem : LayerItem->Children)
			{
				bContainsCompositeObject |= Tuples.Contains(PassItem->Pass.GetEvenIfUnreachable());
			}
		}
	}

	if (bContainsCompositeObject)
	{
		// Rows now hold the replacement objects, so reselect those, and keep replaced layers collapsed
		for (const TPair<UObject*, UObject*>& Pair : Tuples)
		{
			UCompositeLayerBase* OldLayer = Cast<UCompositeLayerBase>(Pair.Key);
			if (OldLayer && CollapsedLayerItems.Remove(OldLayer) > 0)
			{
				if (UCompositeLayerBase* NewLayer = Cast<UCompositeLayerBase>(Pair.Value)) { CollapsedLayerItems.Add(NewLayer); }
			}
		}
		TArray<UObject*> Selection;
		for (const FCompositeActorTreeItemPtr& SelectedItem : TreeView->GetSelectedItems())
		{
			if (!SelectedItem.IsValid() || SelectedItem->IsPassListHeaderItem())
			{
				continue;
			}

			// Reinstancing can invalidate normal weak access before announcing the replacement.
			UObject* SelectedObject = SelectedItem->IsPassItem() ? SelectedItem->Pass.GetEvenIfUnreachable()
				: SelectedItem->IsLayerItem() ? SelectedItem->Layer.GetEvenIfUnreachable()
				: static_cast<UObject*>(SelectedItem->CompositeActor.GetEvenIfUnreachable());
			if (UObject* const* Replacement = Tuples.Find(SelectedObject))
			{
				SelectedObject = *Replacement;
			}
			if (IsValid(SelectedObject))
			{
				Selection.AddUnique(SelectedObject);
			}
		}
		FillCompositeActorTree();
		SelectObjects(Selection, /* bRevealSelection */ false);
		VerifyActiveCompositeActorPiloting();
	}
}

void SCompositePanelLayerTree::OnObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& PropertyChangedEvent)
{
	if (Object->IsA<UCompositePassBase>() && PropertyChangedEvent.GetPropertyName() == FName("DisplayName"))
	{
		OnFilterChanged();
	}

	if (Object->IsA<ACompositeActor>())
	{
		const FName PropertyName = PropertyChangedEvent.GetPropertyName();
		if (PropertyName == GET_MEMBER_NAME_CHECKED(ACompositeActor, CompositeLayers))
		{
			constexpr bool bRefreshTree = true;
			constexpr bool bPreserveSelection = true;
			RefreshCompositeActorLayers(Cast<ACompositeActor>(Object), bRefreshTree, bPreserveSelection);
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(ACompositeActor, CameraActor))
		{
			ACompositeActor* CompositeActor = Cast<ACompositeActor>(Object);
			AActor* CompositeCameraActor = CompositeActor->GetCameraActor().Get();

			if (!IsValid(CompositeCameraActor))
			{
				StopPilotingCamera();
				return;
			}
	
			if (ULevelEditorSubsystem* LevelEditorSubsystem = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>())
			{
				if (CompositeCameraActor != LevelEditorSubsystem->GetPilotLevelActor())
				{
					StopPilotingCamera();
				}
			}
		}
	}
	else if (UCompositeLayerBase* CompositeLayer = Cast<UCompositeLayerBase>(Object))
	{
		// Catch LayerPasses edits from anywhere (details panel, undo of external changes, etc.) so pass rows stay in sync.
		// This can double up with the tree's own explicit refreshes, which is harmless
		if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UCompositeLayerBase, LayerPasses) ||
			PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UCompositeLayerPlate, MediaPasses))
		{
			constexpr bool bRefreshTree = true;
			constexpr bool bPreserveSelection = true;
			RefreshCompositeActorLayers(CompositeLayer->GetTypedOuter<ACompositeActor>(), bRefreshTree, bPreserveSelection);
		}
	}
}

void SCompositePanelLayerTree::CopySelectedItems()
{
	CopySelectedItemsToClipboard();
}

bool SCompositePanelLayerTree::CopySelectedItemsToClipboard()
{
	TArray<UObject*> ObjectsToCopy;

	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	TArray<FCompositeActorTreeItemPtr> OrderedItems;
	for (const FCompositeActorTreeItemPtr& Actor : CompositeActorTreeItems)
	{
		for (const FCompositeActorTreeItemPtr& LayerItem : Actor->Children)
		{
			if (SelectedItems.Contains(LayerItem)) { OrderedItems.Add(LayerItem); }
			for (const FCompositeActorTreeItemPtr& PassItem : LayerItem->Children)
			{
				if (SelectedItems.Contains(PassItem)) { OrderedItems.Add(PassItem); }
			}
		}
	}
	for (const FCompositeActorTreeItemPtr& SelectedItem : OrderedItems)
	{
		if (!SelectedItem.IsValid())
		{
			continue;
		}

		// Selection is homogeneous (pass rows vs actor/layer rows), so only one of these branches applies per copy
		if (SelectedItem->IsPassItem())
		{
			if (UCompositePassBase* CompositePass = SelectedItem->GetCompositePass())
			{
				ObjectsToCopy.Add(CompositePass);
			}
		}
		else if (SelectedItem->HasValidCompositeLayer())
		{
			if (UCompositeLayerBase* CompositeLayer = SelectedItem->GetCompositeLayer())
			{
				ObjectsToCopy.Add(CompositeLayer);
			}
		}
	}

	// A pass shown on two rows is copied once
	TArray<UObject*> DistinctObjectsToCopy;
	for (UObject* Object : ObjectsToCopy) { DistinctObjectsToCopy.AddUnique(Object); }
	if (!Composite::PassMenuUtils::CopyObjectsToClipboard(DistinctObjectsToCopy))
	{
		return false;
	}

	// Only a successful copy supersedes the previous cut's mesh ownership transfer.
	CompositePanelLayerTree::GetPendingCut().Reset();
	return true;
}

bool SCompositePanelLayerTree::CanCopySelectedItems()
{
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	if (!SelectedItems.Num())
	{
		return false;
	}

	const bool bContainsLayerOrPass = SelectedItems.ContainsByPredicate([](const FCompositeActorTreeItemPtr& InTreeItem)
	{
		if (!InTreeItem.IsValid())
		{
			return false;
		}

		if (InTreeItem->IsPassItem())
		{
			return InTreeItem->GetCompositePass() != nullptr;
		}

		return InTreeItem->HasValidCompositeLayer() && InTreeItem->GetCompositeLayer();
	});

	return bContainsLayerOrPass;
}

void SCompositePanelLayerTree::CutSelectedItems()
{
	// Deleting what didn't reach the clipboard would lose it, so a cut only deletes when everything was copied
	if (!CopySelectedItemsToClipboard())
	{
		return;
	}

	CompositePanelLayerTree::FPendingCut& PendingCut = CompositePanelLayerTree::GetPendingCut();
	FPlatformApplicationMisc::ClipboardPaste(PendingCut.ClipboardText);
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	for (const FCompositeActorTreeItemPtr& SelectedItem : SelectedItems)
	{
		if (SelectedItem.IsValid() && SelectedItem->HasValidCompositeLayer())
		{
			if (UCompositeLayerPlate* Plate = Cast<UCompositeLayerPlate>(SelectedItem->GetCompositeLayer()))
			{
				PendingCut.CutPlates.Add(Plate);
			}
		}
	}

	DeleteSelectedItems();
}

bool SCompositePanelLayerTree::CanCutSelectedItems()
{
	return CanCopySelectedItems() && CanDeleteSelectedItems();
}

class FCompositeLayerObjectTextFactory : public FCustomizableTextObjectFactory
{
public:
	FCompositeLayerObjectTextFactory() : FCustomizableTextObjectFactory(GWarn) { }

	virtual bool CanCreateClass(UClass* ObjectClass, bool& bOmitSubObjs) const override
	{
		// Clipboard text can name a class that isn't loaded
		return ObjectClass && ObjectClass->IsChildOf(UCompositeLayerBase::StaticClass());
	}

	virtual void ProcessConstructedObject(UObject* NewObject) override
	{
		check(NewObject);

		if (UCompositeLayerBase* CompositeLayer = Cast<UCompositeLayerBase>(NewObject))
		{
			CompositeLayers.Add(CompositeLayer);
		}
	}

public:
	TArray<UCompositeLayerBase*> CompositeLayers;
};

void SCompositePanelLayerTree::PasteSelectedItems()
{
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	if (SelectedItems.IsEmpty())
	{
		return;
	}

	FString ClipboardContent;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardContent);

	// A selection, and so a copy, holds either passes or layers. Layer text also holds each layer's passes, so check for layers
	// first and read the clipboard as passes only when it has none.
	if (!FCompositeLayerObjectTextFactory().CanCreateObjectsFromText(ClipboardContent))
	{
		if (FCompositePassObjectTextFactory::HasUnresolvedClass(ClipboardContent))
		{
			return;
		}
		FCompositePassObjectTextFactory PassFactory;
		PassFactory.ProcessBuffer(GetTransientPackage(), RF_Transactional, ClipboardContent);
		if (!PassFactory.CompositePasses.IsEmpty())
		{
			PastePassesIntoSelectedItems(PassFactory.CompositePasses, SelectedItems);
		}
		return;
	}

	// A list of composite actors to paste the clipboard contents in, and the layer index to paste at
	TMap<ACompositeActor*, int32> CompositeActorsToPasteTo;
	for (const FCompositeActorTreeItemPtr& SelectedItem : SelectedItems)
	{
		if (SelectedItem.IsValid() && SelectedItem->HasValidCompositeActor())
		{
			if (CompositeActorsToPasteTo.Contains(SelectedItem->CompositeActor.Get()))
			{
				CompositeActorsToPasteTo[SelectedItem->CompositeActor.Get()] = FMath::Max(SelectedItem->LayerIndex + 1, CompositeActorsToPasteTo[SelectedItem->CompositeActor.Get()]);
			}
			else
			{
				CompositeActorsToPasteTo.Add(SelectedItem->CompositeActor.Get(), SelectedItem->LayerIndex + 1);
			}
		}
	}

	if (CompositeActorsToPasteTo.IsEmpty())
	{
		return;
	}

	// A cut's meshes move to the first actor of one paste, while neither that cut nor an earlier
	// paste of it is in effect; any other paste is a copy.
	CompositePanelLayerTree::FPendingCut& PendingCut = CompositePanelLayerTree::GetPendingCut();
	bool bTransferPlateMeshes = !PendingCut.ClipboardText.IsEmpty() && ClipboardContent == PendingCut.ClipboardText
		&& !CompositePanelLayerTree::IsAnyPlateRegistered(PendingCut.CutPlates)
		&& !CompositePanelLayerTree::IsAnyPlateRegistered(PendingCut.PastedPlates);

	FCompositeLayerObjectTextFactory Factory;
	Factory.ProcessBuffer(GetTransientPackage(), RF_Transactional, ClipboardContent);

	if (Factory.CompositeLayers.IsEmpty())
	{
		return;
	}

	TMap<ACompositeActor*, TArray<int32>> LayersToSelect;
	FScopedTransaction PasteLayersTransaction(LOCTEXT("PasteLayersTransaction", "Paste Layers"));
	for (const TPair<ACompositeActor*, int32>& Pair : CompositeActorsToPasteTo)
	{
		ACompositeActor* CompositeActor = Pair.Key;
		int32 IndexToPasteAt = Pair.Value;

		LayersToSelect.Add(CompositeActor, TArray<int32>());
		
		if (bTransferPlateMeshes)
		{
			PendingCut.PastedPlates.Reset();
		}

		for (UCompositeLayerBase* LayerToPaste : Factory.CompositeLayers)
		{
			if (UCompositeLayerBase* NewLayer = UCompositeEditorLibrary::CopyLayer(*CompositeActor, *LayerToPaste, IndexToPasteAt, bTransferPlateMeshes))
			{
				if (UCompositeLayerPlate* NewPlate = bTransferPlateMeshes ? Cast<UCompositeLayerPlate>(NewLayer) : nullptr)
				{
					PendingCut.PastedPlates.Add(NewPlate);
				}

				LayersToSelect[CompositeActor].Add(IndexToPasteAt);
				++IndexToPasteAt;
			}
		}
		bTransferPlateMeshes = false;

		constexpr bool bRefreshTree = false;
		RefreshCompositeActorLayers(CompositeActor, bRefreshTree);
	}

	RefreshAndExpandTreeView();

	for (const TPair<ACompositeActor*, TArray<int32>>& Pair : LayersToSelect)
	{
		SelectCompositeActorLayers(Pair.Key, Pair.Value);
	}
}

void SCompositePanelLayerTree::PastePassesIntoSelectedItems(const TArray<UCompositePassBase*>& InPassesToPaste, const TArray<FCompositeActorTreeItemPtr>& InSelectedItems)
{
	// Layer and media lists on the same plate are independent paste destinations.
	TMap<TPair<UCompositeLayerBase*, bool>, FCompositeActorTreeItemPtr> Targets;
	for (const FCompositeActorTreeItemPtr& Item : InSelectedItems)
	{
		if (!Item.IsValid() || !Item->HasValidCompositeLayer()) { continue; }
		// A plate row pastes into the list the Add Passes To Plate Layer setting picks, like adding or dropping onto it
		const FCompositeActorTreeItemPtr ListItem = ResolveDefaultPassListTarget(Item);
		const TPair<UCompositeLayerBase*, bool> Key(ListItem->GetCompositeLayer(), ListItem->bMediaPass);
		FCompositeActorTreeItemPtr& Target = Targets.FindOrAdd(Key);
		if (!Target.IsValid() || ListItem->IsLayerItem() || (Target->IsPassItem() && ListItem->PassIndex > Target->PassIndex))
		{
			Target = ListItem;
		}
	}

	FScopedTransaction PastePassesTransaction(LOCTEXT("PastePassesTransaction", "Paste Passes"));
	TArray<UObject*> NewObjects;
	for (const auto& Pair : Targets)
	{
		TSharedPtr<ICompositePassListOwner> Owner = Pair.Value->GetPassListOwner();
		if (!Owner.IsValid()) { continue; }
		const int32 InsertIndex = Pair.Value->IsPassItem() ? Pair.Value->PassIndex + 1 : Owner->GetPassesForGroup(INDEX_NONE).Num();
		TArray<UCompositePassBase*> AllowedPasses;
		for (UCompositePassBase* Pass : InPassesToPaste)
		{
			if (IsValid(Pass) && Owner->CanAddPass(Pass->GetClass(), INDEX_NONE, InsertIndex + AllowedPasses.Num()))
			{
				AllowedPasses.Add(Pass);
			}
		}
		if (AllowedPasses.IsEmpty()) { continue; }
		for (int32 Index : Owner->CopyPasses(AllowedPasses, INDEX_NONE, InsertIndex))
		{
			if (UCompositePassBase* NewPass = Owner->GetPass(INDEX_NONE, Index)) { NewObjects.Add(NewPass); }
		}
	}
	if (!NewObjects.IsEmpty())
	{
		FillCompositeActorTree();
		RevealObjects(NewObjects);
	}
}

bool SCompositePanelLayerTree::CanPasteSelectedItems()
{
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	if (SelectedItems.IsEmpty())
	{
		return false;
	}

	// Can't paste unless the clipboard has a string in it
	FString ClipboardContent;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardContent);
	if (ClipboardContent.IsEmpty())
	{
		return false;
	}

	// Layer text also holds each layer's passes, so it is checked first, as PasteSelectedItems does. Pass content needs a selected
	// row that resolves to a target layer.
	FCompositeLayerObjectTextFactory LayerFactory;
	if (!LayerFactory.CanCreateObjectsFromText(ClipboardContent))
	{
		FCompositePassObjectTextFactory PassFactory;
		return !FCompositePassObjectTextFactory::HasUnresolvedClass(ClipboardContent) && PassFactory.CanCreateObjectsFromText(ClipboardContent) && SelectedItems.ContainsByPredicate([](const FCompositeActorTreeItemPtr& InTreeItem)
		{
			return InTreeItem.IsValid() && InTreeItem->GetCompositeLayer();
		});
	}

	// Layer content needs a selected row that resolves to a composite actor
	const bool bHasValidCompositeActor = SelectedItems.ContainsByPredicate([](const FCompositeActorTreeItemPtr& InTreeItem)
	{
		return InTreeItem.IsValid() && InTreeItem->HasValidCompositeActor();
	});

	return bHasValidCompositeActor;
}

void SCompositePanelLayerTree::DuplicateSelectedItems()
{
	const TArray<FCompositeActorTreeItemPtr> Items = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	if (!Items.IsEmpty() && Items[0]->IsPassItem())
	{
		TMap<TPair<UCompositeLayerBase*, bool>, TArray<FCompositeActorTreeItemPtr>> Groups;
		for (const FCompositeActorTreeItemPtr& Item : Items)
		{
			if (Item.IsValid() && Item->HasValidCompositePass())
			{
				TArray<FCompositeActorTreeItemPtr>& Group = Groups.FindOrAdd({ Item->GetCompositeLayer(), Item->bMediaPass });
				// A pass shown on two rows (its layer is in two slots) is duplicated once
				if (!Group.ContainsByPredicate([&Item](const FCompositeActorTreeItemPtr& Other) { return Other->GetCompositePass() == Item->GetCompositePass(); }))
				{
					Group.Add(Item);
				}
			}
		}
		FScopedTransaction Transaction(LOCTEXT("DuplicatePassesTransaction", "Duplicate Passes"));
		TArray<UObject*> NewObjects;
		for (auto& Pair : Groups)
		{
			Pair.Value.Sort([](const FCompositeActorTreeItemPtr& A, const FCompositeActorTreeItemPtr& B) { return A->PassIndex < B->PassIndex; });
			TArray<UCompositePassBase*> Passes;
			for (const FCompositeActorTreeItemPtr& Item : Pair.Value) { Passes.Add(Item->GetCompositePass()); }
			TSharedPtr<ICompositePassListOwner> Owner = Pair.Value.Last()->GetPassListOwner();
			for (int32 Index : Owner->CopyPasses(Passes, INDEX_NONE, Pair.Value.Last()->PassIndex + 1))
			{
				if (UCompositePassBase* NewPass = Owner->GetPass(INDEX_NONE, Index)) { NewObjects.Add(NewPass); }
			}
		}
		FillCompositeActorTree();
		RevealObjects(NewObjects);
		return;
	}
	// Pasting after a failed copy would duplicate whatever was on the clipboard before
	if (CopySelectedItemsToClipboard())
	{
		PasteSelectedItems();
	}
}

bool SCompositePanelLayerTree::CanDuplicateSelectedItems()
{
	return CanCopySelectedItems();
}

void SCompositePanelLayerTree::DeleteSelectedItems()
{
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();

	TSet<ACompositeActor*> ActorsToDelete;
	for (const FCompositeActorTreeItemPtr& Item : SelectedItems)
	{
		// Only actor rows. An empty layer slot has no layer object but is still a layer row, not its actor.
		if (!Item.IsValid() ||
			!Item->IsActorItem() ||
			!Item->HasValidCompositeActor())
		{
			continue;
		}

		ActorsToDelete.Add(Item->CompositeActor.Get());
	}

	TMap<ACompositeActor*, TArray<int32>> LayersToDelete;
	for (const FCompositeActorTreeItemPtr& Item : SelectedItems)
	{
		// Layer rows, including empty layer slots, whose index still points at the slot the row shows
		if (!Item.IsValid() ||
			!Item->IsLayerItem() ||
			!Item->HasValidCompositeLayer())
		{
			continue;
		}

		// Skip any layers whose owning actor is already getting deleted
		if (ActorsToDelete.Contains(Item->CompositeActor.Get()))
		{
			continue;
		}

		if (LayersToDelete.Contains(Item->CompositeActor.Get()))
		{
			LayersToDelete[Item->CompositeActor.Get()].Add(Item->LayerIndex);
		}
		else
		{
			LayersToDelete.Add(Item->CompositeActor.Get(), TArray<int32> { Item->LayerIndex });
		}
	}

	TMap<TPair<UCompositeLayerBase*, bool>, TArray<int32>> PassesToDelete;
	for (const FCompositeActorTreeItemPtr& Item : SelectedItems)
	{
		// Pass rows, including empty pass entries ("Pass not configured"), whose index still points at the entry the row shows
		if (!Item.IsValid() ||
			!Item->IsPassItem() ||
			!Item->IsCurrentPassSlot())
		{
			continue;
		}

		// Skip any passes whose owning actor or layer is already getting deleted
		if (ActorsToDelete.Contains(Item->CompositeActor.Get()))
		{
			continue;
		}

		if (const TArray<int32>* ActorLayersToDelete = LayersToDelete.Find(Item->CompositeActor.Get()))
		{
			if (ActorLayersToDelete->Contains(Item->LayerIndex))
			{
				continue;
			}
		}

		PassesToDelete.FindOrAdd({ Item->GetCompositeLayer(), Item->bMediaPass }).AddUnique(Item->PassIndex);
	}

	if (ActorsToDelete.IsEmpty() && LayersToDelete.IsEmpty() && PassesToDelete.IsEmpty())
	{
		return;
	}

	FScopedTransaction DeleteActorTransaction(LOCTEXT("DeleteTransaction", "Delete Actors/Layers/Passes"));
	
	if (ActorsToDelete.Num())
	{
		for (ACompositeActor* Actor : ActorsToDelete)
		{
			if (IsValid(Actor))
			{
				Actor->Destroy();
			}
		}
	}
	
	if (LayersToDelete.Num())
	{
		FProperty* CompositeLayersProperty = FindFProperty<FProperty>(ACompositeActor::StaticClass(), GET_MEMBER_NAME_CHECKED(ACompositeActor, CompositeLayers));
		check(CompositeLayersProperty);

		for (TPair<ACompositeActor*, TArray<int32>>& CompositeActorLayerList : LayersToDelete)
		{
			ACompositeActor* CompositeActor = CompositeActorLayerList.Key;

			// Remove by index rather than through UCompositeEditorLibrary::RemoveLayers so empty layer slots can be deleted too
			UE::CompositeEditor::Private::RemoveLayersAtIndices(
				*CompositeActor, CompositeLayersProperty, CompositeActor->CompositeLayers, MoveTemp(CompositeActorLayerList.Value));
			
			int32 TreeItemIndex = CompositeActorTreeItems.IndexOfByPredicate([CompositeActor](const FCompositeActorTreeItemPtr& InTreeItem)
			{
				return InTreeItem->CompositeActor.Get() == CompositeActor;
			});

			if (TreeItemIndex != INDEX_NONE && ActorsToDelete.IsEmpty())
			{
				FillCompositeActorTreeItem(CompositeActorTreeItems[TreeItemIndex]);
			}
		}
	}

	if (PassesToDelete.Num())
	{
		for (auto& LayerPassList : PassesToDelete)
		{
			UCompositeLayerBase* CompositeLayer = LayerPassList.Key.Key;

			// RemovePasses handles transaction bookkeeping (Modify + Pre/PostEditChange) and deletes in descending index order
			FCompositeActorTreeItem Target;
			Target.Layer = CompositeLayer;
			Target.bMediaPass = LayerPassList.Key.Value;
			Target.GetPassListOwner()->RemovePasses(INDEX_NONE, LayerPassList.Value);

			ACompositeActor* CompositeActor = CompositeLayer->GetTypedOuter<ACompositeActor>();
			int32 TreeItemIndex = CompositeActorTreeItems.IndexOfByPredicate([CompositeActor](const FCompositeActorTreeItemPtr& InTreeItem)
			{
				return InTreeItem->CompositeActor.Get() == CompositeActor;
			});

			if (TreeItemIndex != INDEX_NONE && ActorsToDelete.IsEmpty())
			{
				FillCompositeActorTreeItem(CompositeActorTreeItems[TreeItemIndex]);
			}
		}
	}

	FillCompositeActorTree();
	SelectObjects({});
}

bool SCompositePanelLayerTree::CanDeleteSelectedItems()
{
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	return !SelectedItems.IsEmpty();
}

void SCompositePanelLayerTree::RenameSelectedItem()
{
	if (!CanRenameSelectedItem())
	{
		return;
	}

	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();

	TSharedPtr<ITableRow> RowWidget = TreeView->WidgetFromItem(SelectedItems[0]);
	if (TSharedPtr<SCompositePanelLayerTreeItemRow> TreeItemRowWidget = StaticCastSharedPtr<SCompositePanelLayerTreeItemRow>(RowWidget))
	{
		TreeItemRowWidget->RequestRename();
	}
}

bool SCompositePanelLayerTree::CanRenameSelectedItem()
{
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	if (SelectedItems.Num() == 1 && SelectedItems[0].IsValid())
	{
		if (SelectedItems[0]->IsPassItem())
		{
			return SelectedItems[0]->GetCompositePass() != nullptr;
		}

		return SelectedItems[0]->HasValidCompositeLayer() && SelectedItems[0]->GetCompositeLayer();
	}

	return false;
}

void SCompositePanelLayerTree::EnableSelectedItems()
{
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();

	bool bAnyEnabled = false;
	for (const FCompositeActorTreeItemPtr& Item : SelectedItems)
	{
		TStrongObjectPtr<ACompositeActor> PinnedCompositeActor = Item->CompositeActor.Pin();
		if (!PinnedCompositeActor.IsValid())
		{
			continue;
		}

		if (Item->IsPassItem())
		{
			if (UCompositePassBase* Pass = Item->GetCompositePass())
			{
				if (Pass->GetIsEnabled())
				{
					bAnyEnabled = true;
				}
			}
		}
		else if (Item->HasValidCompositeLayer())
		{
			if (UCompositeLayerBase* Layer = Item->GetCompositeLayer())
			{
				if (Layer->GetIsEnabled())
				{
					bAnyEnabled = true;
				}
			}
		}
		else if (Item->IsActorItem())
		{
			if (PinnedCompositeActor->GetIsEnabled())
			{
				bAnyEnabled = true;
			}
		}
	}

	const bool bSetEnabled = !bAnyEnabled;

	FScopedTransaction SetEnabledTransaction(LOCTEXT("SetEnabledTransaction", "Set Enabled"));
	for (const FCompositeActorTreeItemPtr& Item : SelectedItems)
	{
		TStrongObjectPtr<ACompositeActor> PinnedCompositeActor = Item->CompositeActor.Pin();
		if (!PinnedCompositeActor.IsValid())
		{
			continue;
		}

		if (Item->IsPassItem())
		{
			if (UCompositePassBase* Pass = Item->GetCompositePass())
			{
				Pass->Modify();
				Pass->SetIsEnabled(bSetEnabled);
			}
		}
		else if (Item->HasValidCompositeLayer())
		{
			if (UCompositeLayerBase* Layer = Item->GetCompositeLayer())
			{
				Layer->Modify();
				Layer->SetIsEnabled(bSetEnabled);
			}
		}
		else if (Item->IsActorItem())
		{
			PinnedCompositeActor->Modify();
			PinnedCompositeActor->SetIsEnabled(bSetEnabled);
		}
	}
}

bool SCompositePanelLayerTree::CanEnableSelectedItems()
{
	TArray<FCompositeActorTreeItemPtr> SelectedItems = TreeView.IsValid() ? TreeView->GetSelectedItems() : TArray<FCompositeActorTreeItemPtr>();
	return !SelectedItems.IsEmpty();
}

#undef LOCTEXT_NAMESPACE
