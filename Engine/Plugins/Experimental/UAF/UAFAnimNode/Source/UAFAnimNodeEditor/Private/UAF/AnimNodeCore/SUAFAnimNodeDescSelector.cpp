// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/SUAFAnimNodeDescSelector.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetThumbnail.h"
#include "BindableValue/UAFBindableTypes.h"
#include "ContentBrowserModule.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IContentBrowserSingleton.h"
#include "IWorkspaceEditor.h"
#include "IWorkspaceEditorModule.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "MRUFavoritesList.h"
#include "PropertyCustomizationHelpers.h"
#include "SDropTarget.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateIconFinder.h"
#include "Styling/StyleDefaults.h"
#include "StructUtils/InstancedStruct.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Textures/SlateIcon.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAFAnimNodeDescFactory.h"
#include "UObject/UnrealType.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUAFAnimNodeDescSelector"

namespace UE::UAF::AnimNodeEditor
{
	namespace Private
	{
		//////////////////////////////////////////////////////////////////////////
		// Wrapper widget to pop up a context menu
		class SContextMenuWrapper : public SCompoundWidget
		{
		public:
			DECLARE_DELEGATE_RetVal(TSharedRef<SWidget>, FOnGetContextMenu)

			SLATE_BEGIN_ARGS(SContextMenuWrapper) {}
				SLATE_DEFAULT_SLOT(FArguments, Content)
				SLATE_EVENT(FOnGetContextMenu, OnGetContextMenu)
			SLATE_END_ARGS()

			void Construct(const FArguments& InArgs)
			{
				OnGetContextMenu = InArgs._OnGetContextMenu;
				ChildSlot
				[
					InArgs._Content.Widget
				];
			}

			virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
			{
				if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton && OnGetContextMenu.IsBound())
				{
					const FWidgetPath WidgetPath = MouseEvent.GetEventPath() ? *MouseEvent.GetEventPath() : FWidgetPath();
					FSlateApplication::Get().PushMenu(
						AsShared(),
						WidgetPath,
						OnGetContextMenu.Execute(),
						MouseEvent.GetScreenSpacePosition(),
						FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu));

					return FReply::Handled();
				}
				return FReply::Unhandled();
			}

		private:
			FOnGetContextMenu OnGetContextMenu;
		};

		// Does this FUAFAnimNodeDesc type implement IUAFAnimNodeDescHasAsset
		static bool IsAssetBackedNodeType(const UScriptStruct* StructType)
		{
			if (StructType == nullptr || !StructType->IsChildOf(FUAFAnimNodeDesc::StaticStruct()))
			{
				return false;
			}

			FInstancedStruct Temp;
			Temp.InitializeAs(StructType);
			return Cast<IUAFAnimNodeDescHasAsset>(&Temp.Get<FUAFAnimNodeDesc>()) != nullptr;
		}

		// The class of asset a node type takes, read off the property the type nominates as its asset. Null for a type
		// with no asset, and for one holding its asset in a property that doesn't say what class it accepts.
		static const UClass* GetNodeTypeAssetClass(const UScriptStruct* StructType)
		{
			if (StructType == nullptr || !StructType->IsChildOf(FUAFAnimNodeDesc::StaticStruct()))
			{
				return nullptr;
			}

			FInstancedStruct Temp;
			Temp.InitializeAs(StructType);
			const IUAFAnimNodeDescHasAsset* HasAsset = Cast<IUAFAnimNodeDescHasAsset>(&Temp.Get<FUAFAnimNodeDesc>());
			if (HasAsset == nullptr)
			{
				return nullptr;
			}

			const FProperty* AssetProperty = FindFProperty<FProperty>(StructType, HasAsset->GetAssetPropertyName());

			// An object property is declared as the class it takes.
			if (const FObjectPropertyBase* ObjectProperty = CastField<const FObjectPropertyBase>(AssetProperty))
			{
				return ObjectProperty->PropertyClass;
			}

			// A bindable object carries the class it accepts as a value, which the default constructed desc above has.
			if (const FStructProperty* StructProperty = CastField<const FStructProperty>(AssetProperty);
				StructProperty != nullptr && StructProperty->Struct == FBindableObject::StaticStruct())
			{
				const FBindableObject* BindableObject = StructProperty->ContainerPtrToValuePtr<FBindableObject>(Temp.GetMemory());
				if (const UClass* BindableClass = BindableObject != nullptr ? BindableObject->GetObjectClass() : nullptr)
				{
					return BindableClass;
				}
			}

			// A type with no single asset property (e.g. motion matching's database array) still takes whatever asset
			// class its factory registration names, provided there is just the one.
			const TArray<UClass*> RegisteredClasses = FUAFAnimNodeDataFactory::GetRegisteredObjectClasses(const_cast<UScriptStruct*>(StructType));
			return RegisteredClasses.Num() == 1 ? RegisteredClasses[0] : nullptr;
		}

		// Whether picking an asset can make this node type, so the asset picker offers it. A Sequence Sampler takes a
		// sequence, but a sequence makes a Sequence Player, so the sampler is offered with the node types that take no
		// asset. A type whose asset class can't be read off it is left to the asset picker.
		static bool IsMadeFromAsset(const UScriptStruct* StructType)
		{
			if (!IsAssetBackedNodeType(StructType))
			{
				return false;
			}

			const UClass* AssetClass = GetNodeTypeAssetClass(StructType);
			if (AssetClass == nullptr)
			{
				return true;
			}

			const UScriptStruct* MadeType = FUAFAnimNodeDataFactory::GetRegisteredDescType(AssetClass);
			return MadeType != nullptr && StructType->IsChildOf(MadeType);
		}

		// A quick-filter button shown above the asset picker
		struct FAssetFilterButtonInfo
		{
			const UClass* AssetClass = nullptr;
			FText Label;
		};

		// Builds a list of asset-type quick-filter buttons info, in display order.
		// we could move these to be registered externally, but for now, hard coded types (which will be hidden if the associated plugin isn't loaded)
		// A type without a button here can't be the filter the picker opens on, since there would be no button showing as
		// toggled on for the user to toggle back off.
		static TArray<FAssetFilterButtonInfo> GetAssetTypeButtons()
		{
			const TPair<FName, FText> FilterButtonTypes[] =
			{
				{ TEXT("AnimSequence"),           LOCTEXT("FilterAnimSequence", "Anim Sequence") },
				{ TEXT("BlendSpace"),             LOCTEXT("FilterBlendSpace", "Blend Space") },
				{ TEXT("UAFAnimTree"),            LOCTEXT("FilterAnimTree", "Anim Tree") },
				{ TEXT("AnimNextStateTree"),      LOCTEXT("FilterStateTree", "State Tree") },
				{ TEXT("UAFLayerStack"),          LOCTEXT("FilterLayerStack", "Layer Stack") },
				{ TEXT("UAFAnimChooserTable"),    LOCTEXT("FilterChooserTable", "Chooser Table") },
				{ TEXT("ProxyAsset"),             LOCTEXT("FilterProxyAsset", "Proxy Asset") },
				{ TEXT("PoseSearchDatabase"),     LOCTEXT("FilterPoseSearchDatabase", "Pose Search Database") },
			};

			TMap<FName, const UClass*> RegisteredByName;
			for (const UClass* Class : FUAFAnimNodeDataFactory::GetRegisteredObjectClasses())
			{
				if (Class != nullptr)
				{
					RegisteredByName.Add(Class->GetFName(), Class);
				}
			}

			TArray<FAssetFilterButtonInfo> Buttons;
			for (const TPair<FName, FText>& DesiredType : FilterButtonTypes)
			{
				if (const UClass* const* Found = RegisteredByName.Find(DesiredType.Key))
				{
					Buttons.Add({ *Found, DesiredType.Value });
				}
			}
			return Buttons;
		}

		// The quick-filter button that stands for AssetClass, so the bar can start on it and show it as toggled on.
		// The picker filters recursively, so a button covers every class at or below its own; a button below AssetClass
		// counts too, since that is the button for the concrete type an abstract property is declared as.
		static const UClass* FindQuickFilterClass(const UClass* AssetClass)
		{
			if (AssetClass == nullptr)
			{
				return nullptr;
			}

			const UClass* BestClass = nullptr;
			for (const FAssetFilterButtonInfo& Button : GetAssetTypeButtons())
			{
				const UClass* ButtonClass = Button.AssetClass;
				if (ButtonClass == nullptr || (!AssetClass->IsChildOf(ButtonClass) && !ButtonClass->IsChildOf(AssetClass)))
				{
					continue;
				}

				// The most derived of the buttons that fit narrows the picker the most while still holding the asset.
				if (BestClass == nullptr || ButtonClass->IsChildOf(BestClass))
				{
					BestClass = ButtonClass;
				}
			}

			return BestClass;
		}

		// The slot that the selector fills, as the descriptor factory needs it to filter assets
		static FUAFAnimNodeDataFactory::FAssetFilterContext MakeFilterContext(bool bAllowModifiers)
		{
			FUAFAnimNodeDataFactory::FAssetFilterContext FilterContext;
			FilterContext.bAllowModifiers = bAllowModifiers;
			return FilterContext;
		}

		// Shared condition for all asset assigmnent (Picker, Drag/Drop, Paste)
		// Check if the factory allows the asset in this slot, and if it is assignable according to the reference filter
		// (block referring to assets from unrelated plugins)
		static bool CanAssignAsset(const TSharedPtr<IAssetReferenceFilter>& ReferenceFilter, const FUAFAnimNodeDataFactory::FAssetFilterContext& FilterContext, const FAssetData& AssetData, FText* OutFailureReason = nullptr)
		{
			if (!FUAFAnimNodeDataFactory::IsAssetAllowed(AssetData, FilterContext))
			{
				return false;
			}

			return !ReferenceFilter.IsValid() || ReferenceFilter->PassesFilter(AssetData, OutFailureReason);
		}

		// Resolves an asset from clipboard text if it is valid (the factory allows it in this slot and it passes the ReferenceFilter)
		static UObject* ResolveRegisteredAssetFromClipboard(const TSharedPtr<IAssetReferenceFilter>& ReferenceFilter, const FUAFAnimNodeDataFactory::FAssetFilterContext& FilterContext)
		{
			FString ClipboardText;
			FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
			ClipboardText.TrimStartAndEndInline();

			if (ClipboardText.IsEmpty())
			{
				return nullptr;
			}

			// Accept both raw object paths ("/Game/Foo.Foo") and export-text references ("Class'/Game/Foo.Foo'")
			const FString ObjectPath = FPackageName::ExportTextPathToObjectPath(ClipboardText);
			const FSoftObjectPath SoftObjectPath(ObjectPath);
			if (!SoftObjectPath.IsAsset())
			{
				return nullptr;
			}

			UObject* Asset = SoftObjectPath.TryLoad();
			if (Asset == nullptr || !CanAssignAsset(ReferenceFilter, FilterContext, FAssetData(Asset)))
			{
				return nullptr;
			}

			return Asset;
		}
	}

	void SUAFAnimNodeDescSelector::Construct(const FArguments& InArgs)
	{
		OnGetSelectionDelegate = InArgs._OnGetSelection;
		OnSetAssetDelegate = InArgs._OnSetAsset;
		OnSetStructDelegate = InArgs._OnSetStruct;
		OnGetNodeTypesDelegate = InArgs._OnGetNodeTypes;
		OnClearDelegate = InArgs._OnClear;
		AssetReferenceFilter = InArgs._AssetReferenceFilter;
		ThumbnailPool = InArgs._ThumbnailPool;
		PropertyHandle = InArgs._PropertyHandle;
		WeakWorkspaceEditor = InArgs._WorkspaceEditor;
		ThumbnailSize = InArgs._ThumbnailSize;
		MenuWidth = InArgs._MenuWidth;
		bShowOtherNodesMenu = InArgs._ShowOtherNodesMenu;
		bAllowModifiers = InArgs._AllowModifiers;

		FSlateFontInfo Font = InArgs._Font;
		if (!Font.HasValidFont())
		{
			Font = FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont");
		}

		// Thumbnail for the currently-selected asset
		const FAssetData CurrentAssetData = GetSelection().Asset;
		ThumbnailAssetPath = CurrentAssetData.GetSoftObjectPath();
		Thumbnail = MakeShared<FAssetThumbnail>(CurrentAssetData, static_cast<uint32>(ThumbnailSize), static_cast<uint32>(ThumbnailSize), ThumbnailPool);

		// A single selector dropdown that lists the assets with a registered factory and, under an "Other Nodes"
		// submenu, the node types that aren't backed by an asset. Picking an asset (or dragging or pasting one onto the
		// selector) swaps the node type to match the asset's factory.
		TSharedRef<SWidget> Selector =
			SNew(SHorizontalBox)

			// Left Side: Thumbnail, with double click to open
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 3.0f, 5.0f, 0.0f)
			[
				// Drop-shadowed tile with a rounded border overlay, matching the regular asset selector
				SNew(SBorder)
					.Visibility(EVisibility::SelfHitTestInvisible)
					.Padding(FMargin(0.0f, 0.0f, 4.0f, 4.0f))
					.BorderImage(FAppStyle::Get().GetBrush("PropertyEditor.AssetTileItem.DropShadow"))
					[
						SNew(SOverlay)
						+ SOverlay::Slot()
						.Padding(1.0f)
						[
							SAssignNew(ThumbnailBorder, SBorder)
								.Padding(0.0f)
								.BorderImage(FStyleDefaults::GetNoBrush())
								.OnMouseDoubleClick(this, &SUAFAnimNodeDescSelector::OnThumbnailDoubleClick)
								[
									SNew(SBox)
										.WidthOverride(static_cast<float>(ThumbnailSize))
										.HeightOverride(static_cast<float>(ThumbnailSize))
										[
											SNew(SWidgetSwitcher)
												.WidgetIndex(this, &SUAFAnimNodeDescSelector::GetThumbnailWidgetIndex)
												// 0: asset thumbnail
												+ SWidgetSwitcher::Slot()
												[
													Thumbnail->MakeThumbnailWidget()
												]
												// 1: node desc struct icon (asset-less node types)
												+ SWidgetSwitcher::Slot()
												.HAlign(HAlign_Center)
												.VAlign(VAlign_Center)
												[
													SNew(SImage)
														.Image(this, &SUAFAnimNodeDescSelector::GetStructIcon)
												]
										]
								]
						]
						// Rounded border drawn on top of the thumbnail, brightening on hover
						+ SOverlay::Slot()
						[
							SNew(SImage)
								.Image(this, &SUAFAnimNodeDescSelector::GetThumbnailBorder)
								.Visibility(EVisibility::SelfHitTestInvisible)
						]
					]
			]
			// Right side: Asset/Node selector dropdown on top, content browser buttons below
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.VAlign(VAlign_Center)
				[
					SNew(SComboButton)
						.OnGetMenuContent(this, &SUAFAnimNodeDescSelector::MakeSelectorMenu)
						.ToolTipText(bShowOtherNodesMenu
							? LOCTEXT("SelectorTooltip", "Select a node asset, or Other Node type")
							: LOCTEXT("AssetSelectorTooltip", "Select the asset this node plays"))
						.ContentPadding(FMargin(0.0f, 0.0f))
						.ButtonContent()
						[
							SNew(STextBlock)
								.Text(this, &SUAFAnimNodeDescSelector::GetButtonText)
								.Font(Font)
						]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 2.0f, 0.0f, 0.0f)
				[
					SNew(SHorizontalBox)
					// "Use Selected Asset from Content Browser"
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2.0f, 0.0f, 2.0f, 0.0f)
					[
						PropertyCustomizationHelpers::MakeUseSelectedButton(
							FSimpleDelegate::CreateSP(this, &SUAFAnimNodeDescSelector::OnUseSelectedAsset),
							FText(),
							TAttribute<bool>::CreateSP(this, &SUAFAnimNodeDescSelector::CanUseSelectedAsset))
					]
					// "Browse to Asset in Content Browser", which alt turns into an Open, icon and tooltip included
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2.0f, 0.0f, 2.0f, 0.0f)
					[
						PropertyCustomizationHelpers::MakeBrowseButton(
							FSimpleDelegate::CreateSP(this, &SUAFAnimNodeDescSelector::OnBrowseToAsset),
							TAttribute<FText>::CreateSP(this, &SUAFAnimNodeDescSelector::GetBrowseToolTip),
							TAttribute<bool>::CreateSP(this, &SUAFAnimNodeDescSelector::IsAssetSelected),
							/*IsActor*/ false,
							TAttribute<const FSlateBrush*>::CreateSP(this, &SUAFAnimNodeDescSelector::GetBrowseIcon))
					]
				]
			];

		// Right-click offers asset Copy/Paste, matching the regular asset selector
		if (InArgs._AllowAssetContextMenu)
		{
			Selector = SNew(Private::SContextMenuWrapper)
				.OnGetContextMenu(this, &SUAFAnimNodeDescSelector::MakeAssetContextMenu)
				[
					Selector
				];
		}

		ChildSlot
		[
			// Drop target so registered assets can be dragged directly onto the selector
			SNew(SDropTarget)
				.OnAllowDrop_Lambda([this](TSharedPtr<FDragDropOperation> DragDropOperation)
					{
						return OnAllowAssetDrop(DragDropOperation);
					})
				.OnDropped_Lambda([this](const FGeometry& Geometry, const FDragDropEvent& DragDropEvent)
					{
						return OnAssetDropped(Geometry, DragDropEvent);
					})
				[
					Selector
				]
		];
	}

	void SUAFAnimNodeDescSelector::Tick(const FGeometry& AllottedGeometry, const double CurrentTime, const float DeltaTime)
	{
		SCompoundWidget::Tick(AllottedGeometry, CurrentTime, DeltaTime);

		// The descriptor can be edited from elsewhere - another selector, the details panel, an undo - and nothing tells
		// the selector when. Polling the path is cheap; rebuilding a thumbnail that hasn't changed is not.
		const FAssetData CurrentAssetData = GetSelection().Asset;
		if (Thumbnail.IsValid() && CurrentAssetData.GetSoftObjectPath() != ThumbnailAssetPath)
		{
			ThumbnailAssetPath = CurrentAssetData.GetSoftObjectPath();
			Thumbnail->SetAsset(CurrentAssetData);
		}
	}

	FUAFAnimNodeDescSelection SUAFAnimNodeDescSelector::GetSelection() const
	{
		return OnGetSelectionDelegate.IsBound() ? OnGetSelectionDelegate.Execute() : FUAFAnimNodeDescSelection();
	}

	bool SUAFAnimNodeDescSelector::CanAssignAsset(const FAssetData& AssetData) const
	{
		return Private::CanAssignAsset(AssetReferenceFilter, Private::MakeFilterContext(bAllowModifiers), AssetData);
	}

	bool SUAFAnimNodeDescSelector::OnAllowAssetDrop(TSharedPtr<FDragDropOperation> DragDropOperation) const
	{
		if (DragDropOperation.IsValid())
		{
			if (DragDropOperation->IsOfType<FAssetDragDropOp>())
			{
				const TSharedPtr<FAssetDragDropOp> AssetOp = StaticCastSharedPtr<FAssetDragDropOp>(DragDropOperation);
				if (AssetOp->GetAssets().Num() == 1)
				{
					return CanAssignAsset(AssetOp->GetAssets()[0]);
				}
			}
		}

		return false;
	}

	FReply SUAFAnimNodeDescSelector::OnAssetDropped(const FGeometry& Geometry, const FDragDropEvent& DragDropEvent)
	{
		if (const TSharedPtr<FAssetDragDropOp> AssetOp = DragDropEvent.GetOperationAs<FAssetDragDropOp>())
		{
			if (AssetOp->GetAssets().Num() == 1)
			{
				// Setting the asset can rebuild the widget that owns this one, so nothing may touch members afterwards.
				OnSetAssetDelegate.ExecuteIfBound(AssetOp->GetAssets()[0].GetAsset());
				return FReply::Handled();
			}
		}

		return FReply::Unhandled();
	}

	bool SUAFAnimNodeDescSelector::IsAssetSelected() const
	{
		return GetSelection().Asset.IsValid();
	}

	bool SUAFAnimNodeDescSelector::IsNonAssetNodeSelected() const
	{
		const UScriptStruct* CommonStruct = GetSelection().Struct;
		return CommonStruct != nullptr && !Private::IsAssetBackedNodeType(CommonStruct);
	}

	int32 SUAFAnimNodeDescSelector::GetThumbnailWidgetIndex() const
	{
		// 0: asset thumbnail (asset-backed node), 1: the node type's struct icon (asset-less / empty / mixed)
		return IsAssetSelected() ? 0 : 1;
	}

	const FSlateBrush* SUAFAnimNodeDescSelector::GetStructIcon() const
	{
		const UScriptStruct* CommonStruct = GetSelection().Struct;
		const UStruct* StructForIcon = (CommonStruct != nullptr) ? static_cast<const UStruct*>(CommonStruct) : UStruct::StaticClass();
		return FSlateIconFinder::FindIconBrushForClass(StructForIcon, "ClassIcon.Object");
	}

	const FSlateBrush* SUAFAnimNodeDescSelector::GetThumbnailBorder() const
	{
		static const FName HoveredBorderName("PropertyEditor.AssetThumbnailBorderHovered");
		static const FName RegularBorderName("PropertyEditor.AssetThumbnailBorder");

		const bool bHovered = ThumbnailBorder.IsValid() && ThumbnailBorder->IsHovered();
		return FAppStyle::Get().GetBrush(bHovered ? HoveredBorderName : RegularBorderName);
	}

	FReply SUAFAnimNodeDescSelector::OnThumbnailDoubleClick(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
	{
		OpenSelectedAsset();
		return FReply::Handled();
	}

	void SUAFAnimNodeDescSelector::OpenSelectedAsset()
	{
		const FAssetData AssetData = GetSelection().Asset;
		if (!AssetData.IsValid() || GEditor == nullptr)
		{
			return;
		}

		if (UObject* Asset = AssetData.GetAsset())
		{
			// Prefer opening the asset as a document within the existing workspace editor if that workspace can open the type.
			if (const TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = WeakWorkspaceEditor.Pin())
			{
				const UE::Workspace::IWorkspaceEditorModule& WorkspaceEditorModule = FModuleManager::LoadModuleChecked<UE::Workspace::IWorkspaceEditorModule>("WorkspaceEditor");
				if (WorkspaceEditorModule.IsDocumentTypeRegisteredForObject(Asset))
				{
					WorkspaceEditor->OpenObjects({Asset});
					return;
				}
			}

			// Otherwise, fall back to the default asset editor.
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset);
		}
	}

	bool SUAFAnimNodeDescSelector::CanUseSelectedAsset() const
	{
		// Replacing the node with a content-browser selection doesn't apply to deliberately asset-less node types
		return !IsNonAssetNodeSelected();
	}

	void SUAFAnimNodeDescSelector::OnUseSelectedAsset()
	{
		FEditorDelegates::LoadSelectedAssetsIfNeeded.Broadcast();

		FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
		TArray<FAssetData> SelectedAssets;
		ContentBrowserModule.Get().GetSelectedAssets(SelectedAssets);

		for (const FAssetData& AssetData : SelectedAssets)
		{
			if (CanAssignAsset(AssetData))
			{
				// Setting the asset can rebuild the widget that owns this one, so nothing may touch members afterwards.
				OnSetAssetDelegate.ExecuteIfBound(AssetData.GetAsset());
				break;
			}
		}
	}

	void SUAFAnimNodeDescSelector::OnBrowseToAsset()
	{
		// Alt turns the button into an Open, the same as the regular asset property row's browse button.
		if (FSlateApplication::Get().GetModifierKeys().IsAltDown())
		{
			OpenSelectedAsset();
			return;
		}

		const FAssetData AssetData = GetSelection().Asset;
		if (AssetData.IsValid() && GEditor != nullptr)
		{
			GEditor->SyncBrowserToObjects(TArray<FAssetData>{ AssetData });
		}
	}

	const FSlateBrush* SUAFAnimNodeDescSelector::GetBrowseIcon() const
	{
		// Hovered with alt held means the click will open the asset instead, so the button shows the edit icon.
		if (IsHovered() && FSlateApplication::Get().GetModifierKeys().IsAltDown())
		{
			return FAppStyle::Get().GetBrush("Icons.Edit");
		}

		return FAppStyle::Get().GetBrush("Icons.BrowseContent");
	}

	FText SUAFAnimNodeDescSelector::GetBrowseToolTip() const
	{
		FFormatNamedArguments Args;
		Args.Add(TEXT("AltOpen"), NSLOCTEXT("PropertyEditor", "HoldAltToOpenText", "(hold Alt to Open instead)"));

		const FAssetData AssetData = GetSelection().Asset;
		if (AssetData.IsValid())
		{
			Args.Add(TEXT("Asset"), FText::AsCultureInvariant(AssetData.AssetName.ToString()));
			return FText::Format(NSLOCTEXT("PropertyEditor", "BrowseToSpecificAssetInContentBrowser", "Browse to '{Asset}' in Content Browser {AltOpen}"), Args);
		}

		return FText::Format(NSLOCTEXT("PropertyEditor", "BrowseToAssetInContentBrowser", "Browse to Asset in Content Browser {AltOpen}"), Args);
	}

	FText SUAFAnimNodeDescSelector::GetButtonText() const
	{
		const FUAFAnimNodeDescSelection Selection = GetSelection();

		if (!Selection.bUniform)
		{
			return NSLOCTEXT("PropertyEditor", "MultipleValues", "Multiple Values");
		}

		if (Selection.Asset.IsValid())
		{
			return FText::FromName(Selection.Asset.AssetName);
		}

		// Without the "Other Nodes" submenu the dropdown only offers assets, so naming the node's type would be naming
		// something this selector can't change.
		if (!bShowOtherNodesMenu)
		{
			return LOCTEXT("SelectAsset", "Select Asset...");
		}

		// Nothing set yet, or a node type that takes no asset and so goes by its own name.
		return Selection.Struct != nullptr
			? Selection.Struct->GetDisplayNameText()
			: LOCTEXT("SelectNode", "Select Node...");
	}

	void SUAFAnimNodeDescSelector::OnClear()
	{
		OnClearDelegate.ExecuteIfBound();
	}

	void SUAFAnimNodeDescSelector::OnAssetPicked(const FAssetData& AssetData)
	{
		// The picker lives in a menu; close it before the owner rebuilds
		FSlateApplication::Get().DismissAllMenus();

		// The owner ignores assets without a registered factory (the picker already filters these out), and setting one
		// can rebuild the widget that owns this one, so nothing may touch members afterwards.
		OnSetAssetDelegate.ExecuteIfBound(AssetData.GetAsset());
	}

	void SUAFAnimNodeDescSelector::OnAssetEnterPressed(const TArray<FAssetData>& SelectedAssets)
	{
		if (SelectedAssets.Num() > 0)
		{
			OnAssetPicked(SelectedAssets[0]);
		}
	}

	bool SUAFAnimNodeDescSelector::CanCopyAsset() const
	{
		// Copy is available when the selection shares a single, non-empty asset
		return GetSelection().Asset.IsValid();
	}

	void SUAFAnimNodeDescSelector::OnCopyAsset() const
	{
		const FAssetData AssetData = GetSelection().Asset;
		if (!AssetData.IsValid())
		{
			return;
		}

		// Write a paste-compatible export-text reference
		const FString ClipboardText = FString::Printf(TEXT("%s'%s'"),
			*AssetData.AssetClassPath.GetAssetName().ToString(),
			*AssetData.GetObjectPathString());

		FPlatformApplicationMisc::ClipboardCopy(*ClipboardText);
	}

	bool SUAFAnimNodeDescSelector::CanPasteAsset() const
	{
		return Private::ResolveRegisteredAssetFromClipboard(AssetReferenceFilter, Private::MakeFilterContext(bAllowModifiers)) != nullptr;
	}

	void SUAFAnimNodeDescSelector::OnPasteAsset()
	{
		// Pasting an asset behaves the same as dropping one: build the node from the asset's factory, retaining
		// existing settings when the type is unchanged.
		if (UObject* Asset = Private::ResolveRegisteredAssetFromClipboard(AssetReferenceFilter, Private::MakeFilterContext(bAllowModifiers)))
		{
			OnSetAssetDelegate.ExecuteIfBound(Asset);
		}
	}

	TSharedRef<SWidget> SUAFAnimNodeDescSelector::MakeAssetContextMenu()
	{
		// Asset-only Copy/Paste menu for the asset selector (distinct from the row's whole-struct copy/paste).
		FMenuBuilder MenuBuilder(/*bCloseAfterSelection*/ true, /*CommandList*/ nullptr);

		MenuBuilder.BeginSection(NAME_None, LOCTEXT("AssetSection", "Asset"));
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("CopyAsset", "Copy"),
				LOCTEXT("CopyAssetTooltip", "Copy the node's asset reference"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCommands.Copy"),
				FUIAction(
					FExecuteAction::CreateSP(this, &SUAFAnimNodeDescSelector::OnCopyAsset),
					FCanExecuteAction::CreateSP(this, &SUAFAnimNodeDescSelector::CanCopyAsset)));

			MenuBuilder.AddMenuEntry(
				LOCTEXT("PasteAsset", "Paste"),
				LOCTEXT("PasteAssetTooltip", "Replace the node from the asset reference on the clipboard"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCommands.Paste"),
				FUIAction(
					FExecuteAction::CreateSP(this, &SUAFAnimNodeDescSelector::OnPasteAsset),
					FCanExecuteAction::CreateSP(this, &SUAFAnimNodeDescSelector::CanPasteAsset)));
		}
		MenuBuilder.EndSection();

		return MenuBuilder.MakeWidget();
	}

	TSharedRef<SWidget> SUAFAnimNodeDescSelector::MakeSelectorMenu()
	{
		const bool bCloseAfterSelection = true;
		FMenuBuilder MenuBuilder(bCloseAfterSelection, /*CommandList*/ nullptr);

		// Node types that picking an asset doesn't make are chosen from a submenu, keeping them out of the asset list below.
		if (bShowOtherNodesMenu && OnSetStructDelegate.IsBound())
		{
			MenuBuilder.BeginSection(NAME_None, LOCTEXT("AnimNodesSection", "Anim Nodes"));
			{
				MenuBuilder.AddSubMenu(
					LOCTEXT("OtherNodes", "Other Nodes"),
					LOCTEXT("OtherNodesTooltip", "Select a node type that picking an asset does not make"),
					FNewMenuDelegate::CreateSP(this, &SUAFAnimNodeDescSelector::BuildOtherNodesSubMenu));
			}
			MenuBuilder.EndSection();
		}

		// Copy/Paste/Clear of the current asset
		MenuBuilder.BeginSection(NAME_None, LOCTEXT("CurrentAssetSection", "Current Asset"));
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("CopyAsset", "Copy"),
				LOCTEXT("CopyAssetTooltip", "Copy the node's asset reference"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCommands.Copy"),
				FUIAction(
					FExecuteAction::CreateSP(this, &SUAFAnimNodeDescSelector::OnCopyAsset),
					FCanExecuteAction::CreateSP(this, &SUAFAnimNodeDescSelector::CanCopyAsset)));

			MenuBuilder.AddMenuEntry(
				LOCTEXT("PasteAsset", "Paste"),
				LOCTEXT("PasteAssetTooltip", "Replace the node from the asset reference on the clipboard"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCommands.Paste"),
				FUIAction(
					FExecuteAction::CreateSP(this, &SUAFAnimNodeDescSelector::OnPasteAsset),
					FCanExecuteAction::CreateSP(this, &SUAFAnimNodeDescSelector::CanPasteAsset)));

			if (OnClearDelegate.IsBound())
			{
				MenuBuilder.AddMenuEntry(
					LOCTEXT("ClearNodeEntry", "Clear"),
					LOCTEXT("ClearNodeEntryTooltip", "Clear the node"),
					FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCommands.Delete"),
					FUIAction(FExecuteAction::CreateSP(this, &SUAFAnimNodeDescSelector::OnClear)));
			}
		}
		MenuBuilder.EndSection();

		// Asset-backed node types are picked by selecting their asset from the content browser
		MenuBuilder.BeginSection(NAME_None, LOCTEXT("BrowseAssets", "Browse"));
		{
			MenuBuilder.AddWidget(MakeAssetPickerWidget(), FText::GetEmpty(), /*bNoIndent*/ true);
		}
		MenuBuilder.EndSection();

		return MenuBuilder.MakeWidget();
	}

	void SUAFAnimNodeDescSelector::BuildOtherNodesSubMenu(FMenuBuilder& MenuBuilder)
	{
		const TArray<const UScriptStruct*> NodeTypes = OnGetNodeTypesDelegate.IsBound() ? OnGetNodeTypesDelegate.Execute() : TArray<const UScriptStruct*>();

		for (const UScriptStruct* StructType : NodeTypes)
		{
			if (StructType == nullptr || Private::IsMadeFromAsset(StructType))
			{
				continue; // selected via the asset picker
			}

			if (StructType->HasMetaData(TEXT("Hidden")))
			{
				continue; // node types opted out of the selector via meta = (Hidden)
			}

			MenuBuilder.AddMenuEntry(
				StructType->GetDisplayNameText(),
				StructType->GetToolTipText(),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateSP(this, &SUAFAnimNodeDescSelector::OnNodeTypePicked, StructType)));
		}
	}

	void SUAFAnimNodeDescSelector::OnNodeTypePicked(const UScriptStruct* InStruct)
	{
		FSlateApplication::Get().DismissAllMenus();

		// Setting the type can rebuild the widget that owns this one, so nothing may touch members afterwards.
		OnSetStructDelegate.ExecuteIfBound(InStruct);
	}

	TSharedRef<SWidget> SUAFAnimNodeDescSelector::MakeAssetPickerWidget()
	{
		FContentBrowserModule& ContentBrowserModule = FModuleManager::Get().LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));

		const FAssetData CurrentAssetData = GetSelection().Asset;

		const TSharedPtr<IAssetReferenceFilter> LocalReferenceFilter = AssetReferenceFilter;

		// The picker is rebuilt each time the dropdown opens; start it narrowed to the type of asset the node already
		// takes, since that is nearly always the type the user is after.
		ActiveAssetTypeFilter = GetDefaultAssetTypeFilterClass();
		bRecentFilterActive = false;

		FAssetPickerConfig AssetPickerConfig;
		// No class filter by default (registered asset classes are arbitrary); narrow via OnShouldFilterAsset instead.
		// The asset-type buttons push a class filter at runtime through SetFilterDelegates.
		AssetPickerConfig.Filter.bRecursiveClasses = true;
		if (const UClass* DefaultFilterClass = ActiveAssetTypeFilter.Get())
		{
			AssetPickerConfig.Filter.ClassPaths.Add(DefaultFilterClass->GetClassPathName());
		}
		// The slot does not change while the dropdown is open, so it is read once here
		const FUAFAnimNodeDataFactory::FAssetFilterContext FilterContext = Private::MakeFilterContext(bAllowModifiers);
		AssetPickerConfig.OnShouldFilterAsset = FOnShouldFilterAsset::CreateLambda([LocalReferenceFilter, FilterContext](const FAssetData& AssetData)
			{
				return !Private::CanAssignAsset(LocalReferenceFilter, FilterContext, AssetData);
			});
		AssetPickerConfig.OnAssetSelected = FOnAssetSelected::CreateSP(this, &SUAFAnimNodeDescSelector::OnAssetPicked);
		AssetPickerConfig.OnAssetEnterPressed = FOnAssetEnterPressed::CreateSP(this, &SUAFAnimNodeDescSelector::OnAssetEnterPressed);
		AssetPickerConfig.InitialAssetViewType = EAssetViewType::List;
		AssetPickerConfig.InitialAssetSelection = CurrentAssetData;
		AssetPickerConfig.bAllowNullSelection = false; // clearing is handled by the explicit Clear entry
		AssetPickerConfig.bFocusSearchBoxWhenOpened = true;
		AssetPickerConfig.bAllowDragging = false;
		AssetPickerConfig.SaveSettingsName = TEXT("UAFBaseNodeAssetPicker");
		AssetPickerConfig.PropertyHandle = PropertyHandle;
		// Lets the asset-type buttons replace the class filter after the picker is created
		AssetPickerConfig.SetFilterDelegates.Add(&SetAssetFilter);

		return SNew(SBox)
			.WidthOverride(MenuWidth)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(2.0f)
				[
					// Row of asset-type quick filters above the asset list
					MakeAssetTypeFilterBar()
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SBox)
						.HeightOverride(300.0f)
						[
							ContentBrowserModule.Get().CreateAssetPicker(AssetPickerConfig)
						]
				]
			];
	}

	const UClass* SUAFAnimNodeDescSelector::GetDefaultAssetTypeFilterClass() const
	{
		const FUAFAnimNodeDescSelection Selection = GetSelection();

		// Mixed selections have no one type to narrow to.
		if (!Selection.bUniform)
		{
			return nullptr;
		}

		// The asset the node carries says what it takes; where it has none yet, the type it is declared to take does.
		if (Selection.Asset.IsValid())
		{
			return Private::FindQuickFilterClass(Selection.Asset.GetClass());
		}

		return Private::FindQuickFilterClass(Private::GetNodeTypeAssetClass(Selection.Struct));
	}

	TSharedRef<SWidget> SUAFAnimNodeDescSelector::MakeAssetTypeFilterBar()
	{
		TSharedRef<SHorizontalBox> FilterBar = SNew(SHorizontalBox);

		for (const Private::FAssetFilterButtonInfo& Button : Private::GetAssetTypeButtons())
		{
			const UClass* AssetClass = Button.AssetClass;
			FilterBar->AddSlot()
				.Padding(2.0)
				.AutoWidth()
				[
					SNew(SCheckBox)
						.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
						.Padding(FMargin(2.0f))
						.ToolTipText(Button.Label)
						.IsChecked_Lambda([this, AssetClass]()
							{
								return ActiveAssetTypeFilter.Get() == AssetClass ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
							})
						.OnCheckStateChanged_Lambda([this, AssetClass](ECheckBoxState NewState)
							{
								OnAssetTypeFilterToggled(AssetClass, NewState);
							})
						[
							SNew(SBox)
								.WidthOverride(16.0f)
								.HeightOverride(16.0f)
								[
									SNew(SImage)
										.Image(FSlateIconFinder::FindIconBrushForClass(AssetClass))
								]
						]
				];
		}

		// Recent assets filter
		FilterBar->AddSlot()
			.Padding(2.0)
			.AutoWidth()
			[
				SNew(SCheckBox)
					.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
					.Padding(FMargin(2.0f))
					.ToolTipText(LOCTEXT("FilterRecent", "Recently accessed assets"))
					.IsChecked_Lambda([this]()
						{
							return bRecentFilterActive ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
						})
					.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
						{
							OnRecentFilterToggled(NewState);
						})
					[
						SNew(SBox)
							.WidthOverride(16.0f)
							.HeightOverride(16.0f)
							[
								SNew(SImage)
									.Image(FAppStyle::GetBrush("Icons.Recent"))
							]
					]
			];

		return FilterBar;
	}

	void SUAFAnimNodeDescSelector::OnAssetTypeFilterToggled(const UClass* AssetClass, ECheckBoxState NewState)
	{
		// Acts like a radio group: checking a type replaces any active one (including Recent), unchecking clears to all
		if (NewState == ECheckBoxState::Checked)
		{
			ActiveAssetTypeFilter = AssetClass;
			bRecentFilterActive = false;
		}
		else
		{
			ActiveAssetTypeFilter = nullptr;
		}
		ApplyAssetTypeFilter();
	}

	void SUAFAnimNodeDescSelector::OnRecentFilterToggled(ECheckBoxState NewState)
	{
		// Part of the same radio group as the type buttons
		bRecentFilterActive = (NewState == ECheckBoxState::Checked);
		if (bRecentFilterActive)
		{
			ActiveAssetTypeFilter = nullptr;
		}
		ApplyAssetTypeFilter();
	}

	void SUAFAnimNodeDescSelector::ApplyAssetTypeFilter()
	{
		// SetFilterDelegates replaces the picker's class filter; OnShouldFilterAsset (registered + referenceable) still
		// applies on top, so an empty filter still shows only valid node assets.
		FARFilter Filter;
		Filter.bRecursiveClasses = true;

		if (bRecentFilterActive)
		{
			Filter.PackageNames = GetRecentAssetPackageNames();
			if (Filter.PackageNames.IsEmpty())
			{
				// No recent assets: restrict to a package that can't exist so the picker shows nothing rather than all
				Filter.PackageNames.Add(FName(TEXT("/UAFAnimNode/__NoRecentAssets__")));
			}
		}
		else if (const UClass* ActiveClass = ActiveAssetTypeFilter.Get())
		{
			Filter.ClassPaths.Add(ActiveClass->GetClassPathName());
		}

		SetAssetFilter.ExecuteIfBound(Filter);
	}

	TArray<FName> SUAFAnimNodeDescSelector::GetRecentAssetPackageNames() const
	{
		// The UAF Browser's "Recent" section is backed by the editor's global recently-opened assets MRU list
		TArray<FName> PackageNames;
		if (GEditor != nullptr)
		{
			if (const UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
			{
				if (const FMainMRUFavoritesList* RecentList = AssetEditorSubsystem->GetRecentlyOpenedAssets())
				{
					const int32 NumItems = RecentList->GetNumItems();
					PackageNames.Reserve(NumItems);
					for (int32 Index = 0; Index < NumItems; ++Index)
					{
						PackageNames.Add(FName(*RecentList->GetMRUItem(Index)));
					}
				}
			}
		}
		return PackageNames;
	}
}

#undef LOCTEXT_NAMESPACE
