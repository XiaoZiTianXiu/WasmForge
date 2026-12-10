// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SModularRigHierarchyTreeView.h"

#include "ControlRig.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "Editor/Hierarchy/DragDrop/ModularRigHierarchyArrayElementDragDropOp.h"
#include "Editor/Hierarchy/DragDrop/ModularRigHierarchyElementDragDropOp.h"
#include "Editor/Hierarchy/Models/ModularRigHierarchyViewModel.h"
#include "Editor/Hierarchy/RigHierarchyTreePersistentState.h"
#include "Editor/Hierarchy/RigHierarchyTreePersistentStateStore.h"
#include "Editor/ControlRigEditor.h"
#include "Framework/Application/SlateApplication.h"
#include "ModularRig.h"
#include "ModularRigController.h"
#include "Rigs/RigHierarchyElements.h"
#include "Settings/ControlRigSettings.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "SModularRigHierarchyTreeView"

const FName SModularRigHierarchyTreeView::Column_Warnings = TEXT("Warnings");
const FName SModularRigHierarchyTreeView::Column_Nativized = TEXT("Nativized");
const FName SModularRigHierarchyTreeView::Column_Connector = TEXT("Connector");
const FName SModularRigHierarchyTreeView::Column_ModuleName = TEXT("ModuleName");
const FName SModularRigHierarchyTreeView::Column_ModuleClass = TEXT("ModuleClass");
const FName SModularRigHierarchyTreeView::Column_ModuleTags = TEXT("ModuleTags");

PRAGMA_DISABLE_DEPRECATION_WARNINGS // Allow to destruct deprecated OldSparseItemInfos
SModularRigHierarchyTreeView::~SModularRigHierarchyTreeView()
{
	using namespace UE::ControlRigEditor;

	if (ArrayConnectorBlankRowStore)
	{
		ArrayConnectorBlankRowStore->OnBlankRowsChanged().Remove(BlankRowsChangedHandle);
	}

	// Retain the state so it gets restored when the tree is constructed anew
	if (FRigHierarchyTreePersistentStateStore::IsFeatureEnabled())
	{
		const UModularRig* ModularRig = WeakViewModel.IsValid() ? WeakViewModel.Pin()->GetModularRig() : nullptr;
		if (ModularRig)
		{
			FRigHierarchyTreePersistentStateStore::Get().StorePersistentState(*ModularRig, *this, ViewName);
		}
	}
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void SModularRigHierarchyTreeView::Construct(const FArguments& InArgs, const TSharedRef<FModularRigHierarchyViewModel>& InViewModel, const FName& InViewName)
{
	WeakViewModel = InViewModel;
	ViewName = InViewName;

	// Shared with the details panel, which edits the same connector arrays by the same display index.
	if (const TSharedPtr<IControlRigBaseEditor> ControlRigEditor = InViewModel->GetControlRigEditor())
	{
		ArrayConnectorBlankRowStore = ControlRigEditor->GetArrayConnectorBlankRowStore();
		if (ArrayConnectorBlankRowStore)
		{
			BlankRowsChangedHandle = ArrayConnectorBlankRowStore->OnBlankRowsChanged().AddSP(this, &SModularRigHierarchyTreeView::OnArrayConnectorBlankRowsChanged);
		}
	}

	bAutoScrollEnabled = InArgs._AutoScrollEnabled;
	FilterText = InArgs._FilterText;
	
	STreeView<TSharedPtr<FModularRigHierarchyTreeElement>>::FArguments SuperArgs;
	SuperArgs.HeaderRow(InArgs._HeaderRow);
	SuperArgs.TreeItemsSource(&RootElements);
	SuperArgs.SelectionMode(ESelectionMode::Multi);
	SuperArgs.OnGenerateRow(this, &SModularRigHierarchyTreeView::MakeTableRowWidget, false);
	SuperArgs.OnGetChildren(this, &SModularRigHierarchyTreeView::HandleGetChildrenForTree);
	SuperArgs.OnSelectionChanged(this, &SModularRigHierarchyTreeView::OnSelectionChanged);
	SuperArgs.OnContextMenuOpening(InArgs._OnContextMenuOpening);
	SuperArgs.HighlightParentNodesForSelection(true);
	SuperArgs.AllowInvisibleItemSelection(true);  //without this we deselect everything when we filter or we collapse
	SuperArgs.OnSetExpansionRecursive(this, &SModularRigHierarchyTreeView::SetExpansionRecursive);

	SuperArgs.ShouldStackHierarchyHeaders_Lambda([]() -> bool {
		return UControlRigEditorSettings::Get()->bShowStackedHierarchy;
	});
	SuperArgs.OnGeneratePinnedRow(this, &SModularRigHierarchyTreeView::MakeTableRowWidget, true);
	SuperArgs.MaxPinnedItems_Lambda([]() -> int32
	{
		return FMath::Max<int32>(1, UControlRigEditorSettings::Get()->MaxStackSize);
	});

	STreeView<TSharedPtr<FModularRigHierarchyTreeElement>>::Construct(SuperArgs);

	if (UModularRigController* ModularRigController = InViewModel->GetModularRigController())
	{
		ModularRigController->OnModified().AddSP(this, &SModularRigHierarchyTreeView::OnModularRigControllerModified);
	}

	if (const FControlRigAssetInterfacePtr ControlRigEditorAssetInterface = InViewModel->GetControlRigAssetInterface())
	{
		ControlRigEditorAssetInterface->OnModularRigCompiled().AddSP(this, &SModularRigHierarchyTreeView::OnPostCompileModularRigs);
	}
}

void SModularRigHierarchyTreeView::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	STreeView<TSharedPtr<FModularRigHierarchyTreeElement, ESPMode::ThreadSafe>>::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	const FGeometry PaintGeometry = GetPaintSpaceGeometry();
	const FVector2D MousePosition = FSlateApplication::Get().GetCursorPos();

	if(PaintGeometry.IsUnderLocation(MousePosition))
	{
		const FVector2D WidgetPosition = PaintGeometry.AbsoluteToLocal(MousePosition);

		static constexpr float SteadyMousePositionTolerance = 5.f;

		if(LastMousePosition.Equals(MousePosition, SteadyMousePositionTolerance))
		{
			TimeAtMousePosition += InDeltaTime;
		}
		else
		{
			LastMousePosition = MousePosition;
			TimeAtMousePosition = 0.0;
		}

		static constexpr float AutoScrollStartDuration = 0.5f; // in seconds
		static constexpr float AutoScrollDistance = 24.f; // in pixels
		static constexpr float AutoScrollSpeed = 150.f;

		if(TimeAtMousePosition > AutoScrollStartDuration && FSlateApplication::Get().IsDragDropping())
		{
			if((WidgetPosition.Y < AutoScrollDistance) || (WidgetPosition.Y > PaintGeometry.Size.Y - AutoScrollDistance))
			{
				if(bAutoScrollEnabled)
				{
					const bool bScrollUp = (WidgetPosition.Y < AutoScrollDistance);

					const float DeltaInSlateUnits = (bScrollUp ? -InDeltaTime : InDeltaTime) * AutoScrollSpeed; 
					ScrollBy(GetCachedGeometry(), DeltaInSlateUnits, EAllowOverscroll::No);
				}
			}
			else
			{
				const TSharedPtr<FModularRigHierarchyTreeElement>* Item = FindItemAtPosition(MousePosition);
				if(Item && Item->IsValid())
				{
					if(!IsItemExpanded(*Item))
					{
						SetItemExpansion(*Item, true);
					}
				}
			}
		}
	}

	if (bRequestRenameSelected)
	{
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda([this](double, float) {
			TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedItems = GetSelectedItems();
			if (SelectedItems.Num() == 1)
			{
				SelectedItems[0]->RequestRename();
			}
			return EActiveTimerReturnType::Stop;
		}));
		bRequestRenameSelected = false;
	}

	// Show the schematic viewport while drag-dropping
	const TSharedPtr<FDragDropOperation> DragDropOp = FSlateApplication::Get().GetDragDroppingContent();
	const bool bIsDragDropping = DragDropOp.IsValid() && DragDropOp->IsOfType<FModularRigHierarchyElementDragDropOp>();
	if (bIsDragDropping)
	{
		constexpr bool bForceShowSchematicViewport = true;
		ShowSchematicViewportOverride.OverrideDuringDragDrop(bForceShowSchematicViewport);
	}
}

TSharedPtr<FModularRigHierarchyTreeElement> SModularRigHierarchyTreeView::FindElement(const FModularRigHierarchyTreeElementKey& InElementKey)
{
	for (TSharedPtr<FModularRigHierarchyTreeElement> Root : RootElements)
	{
		if (TSharedPtr<FModularRigHierarchyTreeElement> Found = FindElement(InElementKey, Root))
		{
			return Found;
		}
	}

	return TSharedPtr<FModularRigHierarchyTreeElement>();
}

TSharedPtr<FModularRigHierarchyTreeElement> SModularRigHierarchyTreeView::FindElement(const FModularRigHierarchyTreeElementKey& InElementKey, TSharedPtr<FModularRigHierarchyTreeElement> CurrentItem)
{
	if (CurrentItem->GetKey() == InElementKey)
	{
		return CurrentItem;
	}

	for (int32 ChildIndex = 0; ChildIndex < CurrentItem->GetChildren().Num(); ++ChildIndex)
	{
		TSharedPtr<FModularRigHierarchyTreeElement> Found = FindElement(InElementKey, CurrentItem->GetChildren()[ChildIndex]);
		if (Found.IsValid())
		{
			return Found;
		}
	}

	return TSharedPtr<FModularRigHierarchyTreeElement>();
}

bool SModularRigHierarchyTreeView::AddElement(const FModularRigHierarchyTreeElementKey& InKey, const FModularRigHierarchyTreeElementKey& InParentKey, bool bApplyFilterText)
{
	if (!WeakViewModel.IsValid())
	{
		return false;
	}
	const TSharedRef<FModularRigHierarchyViewModel> ViewModel = WeakViewModel.Pin().ToSharedRef();

	using namespace UE::ControlRigEditor;

	if(ElementMap.Contains(InKey))
	{
		return false;
	}

	if (!InKey.IsEmpty())
	{
		const FString ModulePath = InKey.GetModulePath().GetPath();

		const UControlRigEditorSettings* Settings = GetDefault<UControlRigEditorSettings>();
		const bool bModuleClassColumnVisible = !Settings->ModularRigHierarchyHiddenColums.Contains(Column_ModuleClass);

		// Don't filter by module class if the related column isn't visible
		bool bFilteredOutModuleClass = !bModuleClassColumnVisible;
		bool bFilteredOutConnector = false;

		const FText FilterTextValue = FilterText.Get();
		TextFilter.SetFilterText(FilterTextValue);
		if(!FilterTextValue.IsEmpty())
		{
			FString KeyStringToSearch = ModulePath;
			FRigHierarchyModulePath(KeyStringToSearch).Split(nullptr, &KeyStringToSearch);
			
			if(!TextFilter.TestTextFilter(FBasicStringFilterExpressionContext(KeyStringToSearch)))
			{
				bFilteredOutConnector |= true;
			}

			if (bModuleClassColumnVisible)
			{
				// The saved path, so a module whose asset is not in memory still matches by name
				const FRigModuleReference* Module = ViewModel->FindModule(*ModulePath);
				const FString ModuleAssetPath = Module ? Module->GetModuleAssetPath().ToString() : FString();
				if (!TextFilter.TestTextFilter(FBasicStringFilterExpressionContext(ModuleAssetPath)))
				{
					bFilteredOutModuleClass |= true;
				}
			}
		}

		TArray<FRigHierarchyModulePath> FilteredConnectors;
		if (const UModularRig* ModularRig = ViewModel->GetModularRig())
		{
			const FModularRigModel& Model = ModularRig->GetModularRigModel();
			
			if (const FRigModuleInstance* Module = ModularRig->FindModule(*ModulePath))
			{
				if (const UControlRig* ModuleRig = Module->GetRig())
				{
					const TArray<FRigModuleConnector>& Connectors = ModuleRig->GetAssetReference().GetRigModuleSettings().ExposedConnectors;

					for (const FRigModuleConnector& Connector : Connectors)
					{
						if (Connector.IsPrimary())
						{
							continue;
						}

						const FRigHierarchyModulePath Key(ModulePath, Connector.Name);
						bool bShouldFilterByConnectorType = true;

						if(!FilterTextValue.IsEmpty())
						{
							const bool bMatchesFilter = TextFilter.TestTextFilter(FBasicStringFilterExpressionContext(Connector.Name));
							if(bFilteredOutConnector)
							{
								if(!bMatchesFilter)
								{
									continue;
								}
							}
							bShouldFilterByConnectorType = !bMatchesFilter;
						}

						if(bShouldFilterByConnectorType)
						{
							if(ViewModel->IsConnectorBeingEdited(Key.GetPathFName()))
							{
								bShouldFilterByConnectorType = false;
							}
						}

						if(bShouldFilterByConnectorType)
						{
							const bool bIsConnected = Model.Connections.HasConnection(FRigElementKey(Key.GetPathFName(), ERigElementType::Connector));

							const bool bShowUnresolvedConnectors = Settings->HasAnyModularRigHierarchyConnectorVisibilityFlags(EModularRigHierarchyEditorConnectorVisibilityFlags::ShowUnresolvedConnectors);
							const bool bShowOptionalConnectors = Settings->HasAnyModularRigHierarchyConnectorVisibilityFlags(EModularRigHierarchyEditorConnectorVisibilityFlags::ShowOptionalConnectors);
							const bool bShowSecondaryConnectors = Settings->HasAnyModularRigHierarchyConnectorVisibilityFlags(EModularRigHierarchyEditorConnectorVisibilityFlags::ShowSecondaryConnectors);

							// An empty array connector isn't an unresolved TODO the way a scalar connector's missing
							// target is - it may legitimately have no elements by design - so an optional array
							// connector's visibility follows the setting regardless of whether it holds any targets.
							const bool bIsOptionalArray = Connector.IsOptional() && Connector.Settings.bIsArray;

							if (bIsOptionalArray || bIsConnected || !bShowUnresolvedConnectors)
							{
								if (Connector.IsOptional())
								{
									if (!bShowOptionalConnectors)
									{
										continue;
									}
								}
								else if (Connector.IsSecondary())
								{
									if (!bShowSecondaryConnectors)
									{
										continue;
									}
								}
							}
						}

						FilteredConnectors.Add(Key);
					}
				}
			}
		}
		
		if (bFilteredOutConnector && 
			bFilteredOutModuleClass &&
			bApplyFilterText && 
			FilteredConnectors.IsEmpty())
		{
			return false;
		}
		
		const TSharedRef<FModularRigHierarchyTreeElement> NewItem =
			FModularRigHierarchyTreeElement::MakeModule(ViewModel, FName(*ModulePath));

		ElementMap.Add(InKey, NewItem);
		if (!InParentKey.IsEmpty())
		{
			ParentMap.Add(InKey, InParentKey);

			TSharedPtr<FModularRigHierarchyTreeElement>* FoundItem = ElementMap.Find(InParentKey);
			check(FoundItem);
			FoundItem->Get()->AddChild(NewItem);
		}
		else
		{
			RootElements.Add(NewItem);
		}

		if (!FRigHierarchyTreePersistentStateStore::IsFeatureEnabled())
		{
			SetItemExpansion(NewItem, true);
		}

		const UModularRig* ModularRig = ViewModel->GetModularRig();
		const URigHierarchy* Hierarchy = ModularRig ? ModularRig->GetHierarchy() : nullptr;

		for (const FRigHierarchyModulePath& FilteredConnectorPath : FilteredConnectors)
		{
			const TSharedRef<FModularRigHierarchyTreeElement> ConnectorItem =
				FModularRigHierarchyTreeElement::MakeConnector(ViewModel, FilteredConnectorPath);
			NewItem->AddChild(ConnectorItem);
			ElementMap.Add(ConnectorItem->GetKey(), ConnectorItem);
			ParentMap.Add(ConnectorItem->GetKey(), InKey);

			const FRigHierarchyModulePath ConnectorPath(ConnectorItem->GetModuleName().ToString(), ConnectorItem->GetConnectorName());
			const FRigElementKey ConnectorElementKey(ConnectorPath.GetPathFName(), ERigElementType::Connector);
			const FRigConnectorElement* ConnectorElement = Hierarchy ? Hierarchy->Find<FRigConnectorElement>(ConnectorElementKey) : nullptr;
			if (ConnectorElement && ConnectorElement->IsArrayConnector())
			{
				const int32 NumTargets = ModularRig->GetModularRigModel().Connections.FindTargetsFromConnector(ConnectorElementKey).Num();
				const int32 NumRows = NumTargets + GetPendingArrayConnectorRowCount(ConnectorElementKey);
				for (int32 DisplayIndex = 0; DisplayIndex < NumRows; ++DisplayIndex)
				{
					const TSharedRef<FModularRigHierarchyTreeElement> ArrayElementItem = FModularRigHierarchyTreeElement::MakeArrayEntry(ViewModel, ConnectorItem, DisplayIndex);
					ConnectorItem->AddChild(ArrayElementItem);
					ElementMap.Add(ArrayElementItem->GetKey(), ArrayElementItem);
					ParentMap.Add(ArrayElementItem->GetKey(), ConnectorItem->GetKey());
				}

				if (!FRigHierarchyTreePersistentStateStore::IsFeatureEnabled())
				{
					// An array connector's header row starts collapsed, hiding its target entries until opened
					SetItemExpansion(ConnectorItem, false);
				}
			}
		}
	}

	return true;
}

bool SModularRigHierarchyTreeView::AddElement(const FRigModuleInstance* InElement, bool bApplyFilterText)
{
	check(InElement);
	
	if (ElementMap.Contains(FModularRigHierarchyTreeElementKey(InElement->Name)))
	{
		return false;
	}

	const UModularRig* ModularRig = WeakViewModel.IsValid() ? WeakViewModel.Pin()->GetModularRig() : nullptr;

	if(!AddElement(FModularRigHierarchyTreeElementKey(InElement->Name), FModularRigHierarchyTreeElementKey(), bApplyFilterText))
	{
		return false;
	}

	if (ElementMap.Contains(FModularRigHierarchyTreeElementKey(InElement->Name)))
	{
		if(ModularRig)
		{
			const FName ParentModuleName = ModularRig->GetParentModuleName(InElement->Name);
			if (!ParentModuleName.IsNone())
			{
				if(const FRigModuleInstance* ParentElement = ModularRig->FindModule(ParentModuleName))
				{
					AddElement(ParentElement, false);

					if(ElementMap.Contains(FModularRigHierarchyTreeElementKey(ParentModuleName)))
					{
						ReparentElement(FModularRigHierarchyTreeElementKey(InElement->Name), FModularRigHierarchyTreeElementKey(ParentModuleName));
					}
				}
			}
		}
	}

	return true;
}

void SModularRigHierarchyTreeView::AddSpacerElement()
{
	AddElement(FModularRigHierarchyTreeElementKey(), FModularRigHierarchyTreeElementKey());
}

bool SModularRigHierarchyTreeView::ReparentElement(const FModularRigHierarchyTreeElementKey& InKey, const FModularRigHierarchyTreeElementKey& InParentKey)
{
	if (InKey.IsEmpty() || InKey == InParentKey)
	{
		return false;
	}

	TSharedPtr<FModularRigHierarchyTreeElement>* FoundItem = ElementMap.Find(InKey);
	if (FoundItem == nullptr)
	{
		return false;
	}

	if (const FModularRigHierarchyTreeElementKey* ExistingParentKey = ParentMap.Find(InKey))
	{
		if (*ExistingParentKey == InParentKey)
		{
			return false;
		}

		if (TSharedPtr<FModularRigHierarchyTreeElement>* ExistingParent = ElementMap.Find(*ExistingParentKey))
		{
			(*ExistingParent)->RemoveChild(*FoundItem);
		}

		ParentMap.Remove(InKey);
	}
	else
	{
		if (InParentKey.IsEmpty())
		{
			return false;
		}

		RootElements.Remove(*FoundItem);
	}

	if (!InParentKey.IsEmpty())
	{
		ParentMap.Add(InKey, InParentKey);

		TSharedPtr<FModularRigHierarchyTreeElement>* FoundParent = ElementMap.Find(InParentKey);
		if(FoundParent)
		{
			(*FoundParent)->AddChild(*FoundItem);
		}
	}
	else
	{
		RootElements.Add(*FoundItem);
	}

	return true;
}

void SModularRigHierarchyTreeView::RefreshTreeView(const bool bRebuildContent, const FOnRigHierarchyTreePersistentStateRestored& OnStateRestored)
{
	using namespace UE::ControlRigEditor;

	if (!WeakViewModel.IsValid())
	{
		OnStateRestored.ExecuteIfBound();
		return;
	}
	const FModularRigHierarchyScopedSuspendDetailsPanelRefresh SuspendDetailsPanelRefresh(WeakViewModel.Pin().ToSharedRef());

	if (FRigHierarchyTreePersistentStateStore::IsFeatureEnabled())
	{
		// New with persistent state store
		const UControlRig* ControlRig = WeakViewModel.Pin()->GetModularRig();
		if (!ControlRig)
		{
			OnStateRestored.ExecuteIfBound();
			return;
		}

		bRebuildContentRequested |= bRebuildContent;

		const TSharedRef<STreeView<TSharedPtr<FModularRigHierarchyTreeElement>>> ThisAsTreeView =
			StaticCastSharedRef<STreeView<TSharedPtr<FModularRigHierarchyTreeElement>>>(SharedThis(this));

		const TSharedPtr<IControlRigBaseEditor> ControlRigEditor = WeakViewModel.IsValid() ? WeakViewModel.Pin()->GetControlRigEditor() : nullptr;

		FRigHierarchyTreePersistentStateStore::Get().RequestTreeRefresh(
			*ControlRig,
			ThisAsTreeView,
			ViewName,
			ControlRigEditor,
			FRigHierarchyTreePersistentStateRebuildItemsRequested::CreateLambda(
				[WeakThis = AsWeak(), this]()
				{
					if (!WeakThis.IsValid())
					{
						return;
					}
	
					if (bRebuildContentRequested)
					{
						RootElements.Reset();
						ElementMap.Reset();
						ParentMap.Reset();

						const UModularRig* ModularRig = WeakViewModel.IsValid() ? WeakViewModel.Pin()->GetModularRig() : nullptr;
						if (ModularRig)
						{
							ModularRig->ForEachModule([&](const FRigModuleInstance* Element)
								{
									constexpr bool bApplyFilterText = true;
									AddElement(Element, bApplyFilterText);
									return true;
								});

							// Display modules that have no instance, for example because their module asset is missing, 
							// too to display warnings for these. 
							ModularRig->GetModularRigModel().ForEachModule([&](const FRigModuleReference* Reference)
								{
									if (!ModularRig->FindModule(Reference->Name))
									{
										AddElement(FModularRigHierarchyTreeElementKey(Reference->Name), FModularRigHierarchyTreeElementKey());
									}
									return true;
								});

							if (RootElements.Num() > 0)
							{
								AddSpacerElement();
							}
						}

						bRebuildContentRequested = false;
					}
				}),
			OnStateRestored
		);

		return;
	}

	// Old without persistent state store
	PRAGMA_DISABLE_DEPRECATION_WARNINGS

	TMap<FModularRigHierarchyTreeElementKey, bool> ExpansionState;
	TArray<FName> Selection;

	if(bRebuildContent)
	{
		for (const TPair<FModularRigHierarchyTreeElementKey, TSharedPtr<FModularRigHierarchyTreeElement>>& Pair : ElementMap)
		{
			ExpansionState.FindOrAdd(Pair.Key) = IsItemExpanded(Pair.Value);
		}

		// internally save expansion states before rebuilding the tree, so the states can be restored later
		SaveAndClearSparseItemInfos();

		RootElements.Reset();
		ElementMap.Reset();
		ParentMap.Reset();

		Selection = GetSelectedModuleNames();
	}

	if(bRebuildContent)
	{
		const UModularRig* ModularRig = WeakViewModel.Pin()->GetModularRig();
		if(ModularRig)
		{
			ModularRig->ForEachModule([&](const FRigModuleInstance* Element)
			{
				AddElement(Element, true);
				return true;
			});

			ModularRig->GetModularRigModel().ForEachModule([&](const FRigModuleReference* Reference)
			{
				if (!ModularRig->FindModule(Reference->Name))
				{
					AddElement(FModularRigHierarchyTreeElementKey(Reference->Name));
				}
				return true;
			});

			// expand all elements upon the initial construction of the tree, except array connector
			// headers, which start collapsed so their target entries stay hidden until opened
			if (ExpansionState.Num() < ElementMap.Num())
			{
				for (const TPair<FModularRigHierarchyTreeElementKey, TSharedPtr<FModularRigHierarchyTreeElement>>& Element : ElementMap)
				{
					if (!ExpansionState.Contains(Element.Key))
					{
						SetItemExpansion(Element.Value, !Element.Value->IsArrayConnectorHeader());
					}
				}
			}

			for (const auto& Pair : ElementMap)
			{
				RestoreSparseItemInfos(Pair.Value);
			}

			if (RootElements.Num() > 0)
			{
				AddSpacerElement();
			}
		}
	}
	else
	{
		if (RootElements.Num()> 0)
		{
			// elements may be added at the end of the list after a spacer element
			// we need to remove the spacer element and re-add it at the end
			RootElements.RemoveAll([](TSharedPtr<FModularRigHierarchyTreeElement> InElement)
			{
				return InElement->GetKey().IsEmpty();
			});
			AddSpacerElement();
		}
	}

	RequestTreeRefresh();
	ClearSelection();

	if(!Selection.IsEmpty())
	{
		TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedElements;
		for(const FName& SelectedModuleName : Selection)
		{
			if(const TSharedPtr<FModularRigHierarchyTreeElement> ElementToSelect = FindElement(FModularRigHierarchyTreeElementKey(SelectedModuleName)))
			{
				SelectedElements.Add(ElementToSelect);
			}
		}
		if(!SelectedElements.IsEmpty())
		{
			SetSelection(SelectedElements, ESelectInfo::OnNavigation);
		}
	}

	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

TSharedRef<ITableRow> SModularRigHierarchyTreeView::MakeTableRowWidget(TSharedPtr<FModularRigHierarchyTreeElement> InItem,
	const TSharedRef<STableViewBase>& OwnerTable, bool bPinned)
{
	return InItem->MakeTreeRowWidget(OwnerTable, InItem.ToSharedRef(), SharedThis(this), bPinned);
}

void SModularRigHierarchyTreeView::HandleGetChildrenForTree(TSharedPtr<FModularRigHierarchyTreeElement> InItem,
	TArray<TSharedPtr<FModularRigHierarchyTreeElement>>& OutChildren)
{
	OutChildren = InItem.Get()->GetChildren();
}

TArray<FName> SModularRigHierarchyTreeView::GetSelectedModuleNames() const
{
	TArray<FName> ModuleNames;
	TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedElements = GetSelectedItems();
	for(const TSharedPtr<FModularRigHierarchyTreeElement>& SelectedElement : SelectedElements)
	{
		if (SelectedElement.IsValid())
		{
			ModuleNames.AddUnique(SelectedElement->GetModuleName());
		}
	}
	return ModuleNames;
}

void SModularRigHierarchyTreeView::SetSelection(const TArray<TSharedPtr<FModularRigHierarchyTreeElement>>& InSelection, const ESelectInfo::Type SelectInfo)
{
	ClearSelection();
	SetItemSelection(InSelection, true, SelectInfo);
}

const TSharedPtr<FModularRigHierarchyTreeElement>* SModularRigHierarchyTreeView::FindItemAtPosition(FVector2D InScreenSpacePosition) const
{
	if (ItemsPanel.IsValid() && SListView<TSharedPtr<FModularRigHierarchyTreeElement>>::HasValidItemsSource())
	{
		FArrangedChildren ArrangedChildren(EVisibility::Visible);
		const int32 Index = FindChildUnderPosition(ArrangedChildren, InScreenSpacePosition);
		if (ArrangedChildren.IsValidIndex(Index))
		{
			TSharedRef<SModularRigHierarchyTreeItem> ItemWidget = StaticCastSharedRef<SModularRigHierarchyTreeItem>(ArrangedChildren[Index].Widget);
			if (ItemWidget->WeakRigTreeElement.IsValid())
			{
				const FModularRigHierarchyTreeElementKey Key = ItemWidget->WeakRigTreeElement.Pin()->GetKey();
				const TSharedPtr<FModularRigHierarchyTreeElement>* ResultPtr = SListView<TSharedPtr<FModularRigHierarchyTreeElement>>::GetItems().FindByPredicate([Key](const TSharedPtr<FModularRigHierarchyTreeElement>& Item) -> bool
					{
						return Item->GetKey() == Key;
					});

				if (ResultPtr)
				{
					return ResultPtr;
				}
			}
		}
	}
	return nullptr;
}

void SModularRigHierarchyTreeView::OnSelectionChanged(TSharedPtr<FModularRigHierarchyTreeElement> Selection, ESelectInfo::Type SelectInfo)
{
	if (SelectInfo == ESelectInfo::Direct ||
		bIsPerformingSelection ||
		!WeakViewModel.IsValid())
	{
		return;
	}

	const TGuardValue<bool> GuardSelection(bIsPerformingSelection, true);

	ClearHighlightedItems();

	const TArray<FName> NewSelection = GetSelectedModuleNames();
	WeakViewModel.Pin()->SelectModules(NewSelection);
}

void SModularRigHierarchyTreeView::OnModularRigControllerModified(EModularRigNotification Notif, const FRigModuleReference* Module)
{
	switch (Notif)
	{
	case EModularRigNotification::ModuleSelected:
	case EModularRigNotification::ModuleDeselected:
	{
		if (!bIsPerformingSelection &&
			WeakViewModel.IsValid())
		{
			const TGuardValue<bool> GuardSelection(bIsPerformingSelection, true);

			const TArray<FName> SelectedModuleNames = WeakViewModel.Pin()->GetSelection();
			TArray<TSharedPtr<FModularRigHierarchyTreeElement>> NewSelection;
			for (const FName& SelectedModuleName : SelectedModuleNames)
			{
				if (const TSharedPtr<FModularRigHierarchyTreeElement> ModuleTreeElement = FindElement(FModularRigHierarchyTreeElementKey(SelectedModuleName)))
				{
					NewSelection.Add(ModuleTreeElement);
				}
			}

			SetSelection(NewSelection, ESelectInfo::OnNavigation);
		}
		break;
	}
	case EModularRigNotification::ModuleAdded:
	case EModularRigNotification::ModuleRenamed:
	case EModularRigNotification::ModuleRemoved:
	case EModularRigNotification::ModuleReparented:
	case EModularRigNotification::ModuleReordered:
	case EModularRigNotification::ConnectionChanged:
	case EModularRigNotification::ModuleConfigValueChanged:
	case EModularRigNotification::ModuleShortNameChanged:
	case EModularRigNotification::ModuleClassChanged:
	{
		RefreshTreeView();

		break;
	}
	default:
	{
		break;
	}
	}
}

void SModularRigHierarchyTreeView::OnPostCompileModularRigs(FRigVMEditorAssetInterfacePtr InBlueprint)
{
	RefreshTreeView();

	const TSharedPtr<FModularRigHierarchyViewModel> ViewModel = WeakViewModel.IsValid() ? WeakViewModel.Pin() : nullptr;
	if (ViewModel.IsValid())
	{
		TArray<TSharedPtr<FModularRigHierarchyTreeElement>> SelectedElements;
		Algo::Transform(ViewModel->GetSelection(), SelectedElements, [this](const FName& ModuleName)
			{
				return FindElement(FModularRigHierarchyTreeElementKey(ModuleName));
			});

		SetSelection(SelectedElements, ESelectInfo::OnNavigation);
	}
}

void SModularRigHierarchyTreeView::SetExpansionRecursive(TSharedPtr<FModularRigHierarchyTreeElement> InElement, bool bShouldBeExpanded)
{
	SetItemExpansion(InElement, bShouldBeExpanded);

	for (int32 ChildIndex = 0; ChildIndex < InElement->GetChildren().Num(); ++ChildIndex)
	{
		SetExpansionRecursive(InElement->GetChildren()[ChildIndex], bShouldBeExpanded);
	}
}

FReply SModularRigHierarchyTreeView::OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
	{
		return FReply::Unhandled();
	}

	TArray<FName> ModuleNames;
	for (const TSharedPtr<FModularRigHierarchyTreeElement>& SelectedItem : GetSelectedItems())
	{
		// Only primary rows can be dragged. Secondaries cannot be rearranged, array elements can only be rearranged by dragging their drag handle.
		if (SelectedItem.IsValid() &&
			!SelectedItem->GetKey().IsEmpty() &&
			!SelectedItem->IsArrayElement() &&
			SelectedItem->IsPrimary())
		{
			ModuleNames.Add(SelectedItem->GetKey().GetModulePath().GetPathFName());
		}
	}

	if (ModuleNames.Num() > 0)
	{
		const TSharedRef<FModularRigHierarchyElementDragDropOp> DragDropOp = FModularRigHierarchyElementDragDropOp::New(MoveTemp(ModuleNames));
		return FReply::Handled().BeginDragDrop(DragDropOp);
	}

	return FReply::Unhandled();
}

TOptional<EItemDropZone> SModularRigHierarchyTreeView::OnCanAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FModularRigHierarchyTreeElement> TargetItem)
{
	const TOptional<EItemDropZone> InvalidDropZone;
	TOptional<EItemDropZone> ReturnDropZone = DropZone;

	if (const TSharedPtr<FModularRigHierarchyArrayElementDragDropOp> ArrayElementOp = DragDropEvent.GetOperationAs<FModularRigHierarchyArrayElementDragDropOp>())
	{
		if (!TargetItem.IsValid() ||
			!TargetItem->IsArrayElement() ||
			(DropZone != EItemDropZone::AboveItem && DropZone != EItemDropZone::BelowItem))
		{
			return InvalidDropZone;
		}

		if (TargetItem->GetModuleName() != ArrayElementOp->GetModuleName() ||
			TargetItem->GetConnectorName() != ArrayElementOp->GetConnectorName())
		{
			return InvalidDropZone;
		}

		return DropZone;
	}

	const TSharedPtr<FModularRigHierarchyViewModel> ViewModel = WeakViewModel.Pin();

	if(DropZone == EItemDropZone::BelowItem || DropZone == EItemDropZone::AboveItem)
	{
		DropZone = EItemDropZone::OntoItem;

		if (ViewModel.IsValid() &&
			TargetItem.IsValid())
		{
			TSharedPtr<FModularRigHierarchyTreeElement> ChildTargetItem;
			Swap(TargetItem, ChildTargetItem);

			if(const FRigModuleReference* ChildModule = ViewModel->FindModule(ChildTargetItem->GetModuleName()))
			{
				if(const FRigModuleReference* ParentModule = ViewModel->FindModule(ChildModule->ParentModuleName))
				{
					if(const TSharedPtr<FModularRigHierarchyTreeElement> ParentItem = FindElement(FModularRigHierarchyTreeElementKey(ParentModule->Name)))
					{
						TargetItem = ParentItem;
					}
				}
			}
		}
	}

	if(DropZone != EItemDropZone::OntoItem)
	{
		return InvalidDropZone;
	}

	TSharedPtr<FAssetDragDropOp> AssetDragDropOperation = DragDropEvent.GetOperationAs<FAssetDragDropOp>();
	TSharedPtr<FModularRigHierarchyElementDragDropOp> ModuleDragDropOperation = DragDropEvent.GetOperationAs<FModularRigHierarchyElementDragDropOp>();
	if (AssetDragDropOperation)
	{
		for (const FAssetData& AssetData : AssetDragDropOperation->GetAssets())
		{
			static const UEnum* ControlTypeEnum = StaticEnum<EControlRigType>();
			const FString ControlRigTypeStr = AssetData.GetTagValueRef<FString>(TEXT("ControlRigType"));
			if (ControlRigTypeStr.IsEmpty())
			{
				ReturnDropZone.Reset();
				break;
			}

			const EControlRigType ControlRigType = static_cast<EControlRigType>(ControlTypeEnum->GetValueByName(*ControlRigTypeStr));
			if (ControlRigType != EControlRigType::RigModule)
			{
				ReturnDropZone.Reset();
				break;
			}
		}
	}
	else if(ModuleDragDropOperation)
	{
		if(TargetItem.IsValid())
		{
			// we cannot drag a module onto itself
			if(ModuleDragDropOperation->GetModules().Contains(TargetItem->GetModuleName()))
			{
				return InvalidDropZone;
			}
		}
	}
	else
	{
		ReturnDropZone.Reset();
	}

	return ReturnDropZone;
}


namespace UE::ControlRigEditor::ModularRigHierarchyTreeView::OnAcceptDropDetails
{
	/** An entry in the displayed array */
	struct FArrayConnectorSlot
	{
		FRigElementKey Target;
		bool bIsEmpty = false;
	};

	/** The outcome of reordering one entry within an array connector's display sequence. */
	struct FArrayConnectorReorderResult
	{
		/** The committed targets in their new order (feeds ResolveConnector). */
		TArray<FRigElementKey> Targets;

		/** The display-row indices that are empty (pending) after the move. */
		TArray<int32> BlankDisplayIndices;

		/** True when the committed order changed. Moving an empty row alone leaves the committed order untouched. */
		bool bTargetsChanged = false;
	};

	/**
	 * Moves the entry at InSourceDisplayIndex to the drop position within an array connector's display sequence, 
	 * returning the new committed order and empty-row indices. Returns false if dropping is not possible.
	 */
	[[nodiscard]] static bool ComputeArrayConnectorReorder(
		const TArray<FRigElementKey>& InTargets,
		const TArray<int32>& InBlankDisplayIndices,
		const int32 InSourceDisplayIndex,
		const int32 InTargetDisplayIndex,
		const bool bInDropBelow,
		FArrayConnectorReorderResult& OutResult)
	{
		const int32 NumRows = InTargets.Num() + InBlankDisplayIndices.Num();

		const bool bSourceInRange = InSourceDisplayIndex >= 0 && InSourceDisplayIndex < NumRows;
		const bool bTargetInRange = InTargetDisplayIndex >= 0 && InTargetDisplayIndex < NumRows;
		if (!bSourceInRange || !bTargetInRange)
		{
			return false;
		}

		// Build the display-ordered slot list. Each index is an empty row if it is in the pending set,
		// otherwise it takes the next committed target in order.
		TArray<FArrayConnectorSlot> Slots;
		Slots.Reserve(NumRows);
		int32 NextTargetIndex = 0;
		for (int32 DisplayIndex = 0; DisplayIndex < NumRows; ++DisplayIndex)
		{
			FArrayConnectorSlot Slot;
			Slot.bIsEmpty = InBlankDisplayIndices.Contains(DisplayIndex);
			if (!Slot.bIsEmpty && InTargets.IsValidIndex(NextTargetIndex))
			{
				Slot.Target = InTargets[NextTargetIndex++];
			}
			Slots.Add(Slot);
		}

		// Translate the above/below drop into an insertion index, then account for the removal of the source
		// shifting everything after it down by one.
		int32 InsertIndex = InTargetDisplayIndex + (bInDropBelow ? 1 : 0);
		if (InsertIndex > InSourceDisplayIndex)
		{
			--InsertIndex;
		}
		InsertIndex = FMath::Clamp(InsertIndex, 0, NumRows - 1);
		if (InsertIndex == InSourceDisplayIndex)
		{
			return false;
		}

		const FArrayConnectorSlot MovedSlot = Slots[InSourceDisplayIndex];
		Slots.RemoveAt(InSourceDisplayIndex);
		Slots.Insert(MovedSlot, InsertIndex);

		// Read the new committed order off the non-empty slots and the new empty indices off the empty slots.
		OutResult.Targets.Reset();
		OutResult.BlankDisplayIndices.Reset();
		for (int32 DisplayIndex = 0; DisplayIndex < Slots.Num(); ++DisplayIndex)
		{
			if (Slots[DisplayIndex].bIsEmpty)
			{
				OutResult.BlankDisplayIndices.Add(DisplayIndex);
			}
			else
			{
				OutResult.Targets.Add(Slots[DisplayIndex].Target);
			}
		}

		OutResult.bTargetsChanged = OutResult.Targets != InTargets;
		return true;
	}
}

FReply SModularRigHierarchyTreeView::OnAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FModularRigHierarchyTreeElement> TargetItem)
{
	using namespace UE::ControlRigEditor::ModularRigHierarchyTreeView::OnAcceptDropDetails;

	const TSharedPtr<FModularRigHierarchyViewModel> ViewModel = WeakViewModel.Pin();
	if (!ViewModel.IsValid())
	{
		return FReply::Unhandled();
	}

	if (const TSharedPtr<FModularRigHierarchyArrayElementDragDropOp> ArrayElementOp = DragDropEvent.GetOperationAs<FModularRigHierarchyArrayElementDragDropOp>())
	{
		const UModularRig* ModularRig = ViewModel->GetModularRig();
		if (!ModularRig ||
			!ArrayConnectorBlankRowStore ||
			!TargetItem.IsValid() ||
			!TargetItem->IsArrayElement())
		{
			return FReply::Unhandled();
		}

		const FRigHierarchyModulePath ConnectorPath(ArrayElementOp->GetModuleName().ToString(), ArrayElementOp->GetConnectorName());
		const FRigElementKey ConnectorKey(ConnectorPath.GetPathFName(), ERigElementType::Connector);

		const TArray<FRigElementKey> Targets = ModularRig->GetModularRigModel().Connections.FindTargetsFromConnector(ConnectorKey);

		const TArray<int32> BlankDisplayIndices = ArrayConnectorBlankRowStore->GetBlankRowIndices(ConnectorKey);

		const bool bDropBelow = DropZone == EItemDropZone::BelowItem;

		FArrayConnectorReorderResult ReorderResult;
		const bool bMoved = ComputeArrayConnectorReorder(
			Targets,
			BlankDisplayIndices,
			ArrayElementOp->GetDragFromIndex(),
			TargetItem->GetArrayIndex(),
			bDropBelow,
			ReorderResult);
		if (!bMoved)
		{
			return FReply::Unhandled();
		}

		// One transaction spans the empty-row change and the model change so undo/redo revert them together.
		const FScopedTransaction Transaction(LOCTEXT("ReorderArrayConnectorEntry", "Reorder Connector Entry"));

		ArrayConnectorBlankRowStore->SetBlankRowIndices(ConnectorKey, ReorderResult.BlankDisplayIndices);

		// A resolved-row move re-resolves the connector (which rebuilds the tree and reads the new empty
		// indices back). A move of an empty row alone changes no model state, so just refresh the tree.
		if (ReorderResult.bTargetsChanged)
		{
			ViewModel->ResolveConnector(ConnectorKey, ReorderResult.Targets);
		}
		else
		{
			RefreshTreeView();
		}

		return FReply::Handled();
	}

	int32 NewModuleIndex = INDEX_NONE;

	if(DropZone == EItemDropZone::BelowItem || DropZone == EItemDropZone::AboveItem)
	{
		if (TargetItem.IsValid())
		{
			TSharedPtr<FModularRigHierarchyTreeElement> ChildTargetItem;
			Swap(TargetItem, ChildTargetItem);

			if(const FRigModuleReference* ChildModule = ViewModel->FindModule(ChildTargetItem->GetModuleName()))
			{
				TArray<FRigModuleReference*> Children;
				if(const FRigModuleReference* ParentModule = ViewModel->FindModule(ChildModule->ParentModuleName))
				{
					Children = ParentModule->CachedChildren;

					if(const TSharedPtr<FModularRigHierarchyTreeElement> ParentItem = FindElement(FModularRigHierarchyTreeElementKey(ParentModule->Name)))
					{
						TargetItem = ParentItem;
					}
				}
				else
				{
					Children = ViewModel->GetRootModules();
				}

				for(int32 ChildIndex = 0; ChildIndex < Children.Num(); ChildIndex++)
				{
					if(Children[ChildIndex] == ChildModule)
					{
						NewModuleIndex = ChildIndex;
						break;
					}
				}
			}
		}

		DropZone = EItemDropZone::OntoItem;
	}

	FName ParentModuleName = NAME_None;
	if (TargetItem.IsValid())
	{
		ParentModuleName = TargetItem->GetModuleName();
	}

	TSharedPtr<FAssetDragDropOp> AssetDragDropOperation = DragDropEvent.GetOperationAs<FAssetDragDropOp>();
	TSharedPtr<FModularRigHierarchyElementDragDropOp> ModuleDragDropOperation = DragDropEvent.GetOperationAs<FModularRigHierarchyElementDragDropOp>();
	if (AssetDragDropOperation)
	{
		const int32 NumAssets = AssetDragDropOperation->GetAssets().Num();
		const FText TransactionText = FText::Format(LOCTEXT("DropNewModulesTransaction", "Add {0}|plural(one=Module,other=Modules)"), NumAssets);
		const FScopedTransaction DropNewModulesTransaction(TransactionText);

		for (const FAssetData& AssetData : AssetDragDropOperation->GetAssets())
		{
			static const UEnum* ControlTypeEnum = StaticEnum<EControlRigType>();
			const FString ControlRigTypeStr = AssetData.GetTagValueRef<FString>(TEXT("ControlRigType"));
			if (ControlRigTypeStr.IsEmpty())
			{
				continue;
			}

			const EControlRigType ControlRigType = static_cast<EControlRigType>(ControlTypeEnum->GetValueByName(*ControlRigTypeStr));
			if (ControlRigType != EControlRigType::RigModule)
			{
				continue;
			}

			if(FControlRigAssetInterfacePtr AssetBlueprint = AssetData.GetAsset())
			{
				FControlRigAssetStrongReference Source = AssetBlueprint->GetControlRigAssetReference();
				ViewModel->AddModule(Source, ParentModuleName);
			}
			else if (TScriptInterface<IControlRigRuntimeAssetInterface> GeneratedClass = AssetData.GetAsset())
			{
				FControlRigAssetStrongReference Source(GeneratedClass.GetObject());
				ViewModel->AddModule(Source, ParentModuleName);
			}
			else
			{
				continue;
			}
		}

		return FReply::Handled();
	}
	else if (ModuleDragDropOperation)
	{
		const TArray<FName> ModuleNames = ModuleDragDropOperation->GetModules();

		const FText TransactionText = FText::Format(LOCTEXT("ReparentModulesTransaction", "Reparent {0}|plural(one=Module,other=Modules)"), ModuleNames.Num());
		const FScopedTransaction ReparentModulesTransaction(TransactionText);

		ViewModel->ReparentModules(ModuleNames, ParentModuleName, NewModuleIndex);
	}

	return FReply::Unhandled();
}

void SModularRigHierarchyTreeView::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(ArrayConnectorBlankRowStore);
}

FString SModularRigHierarchyTreeView::GetReferencerName() const
{
	return TEXT("SModularRigHierarchyTreeView");
}

TArray<FRigElementKey> SModularRigHierarchyTreeView::GetConnectorTargets(const FRigElementKey& InConnectorKey) const
{
	TArray<FRigElementKey> Result;
	const TSharedPtr<FModularRigHierarchyViewModel> ViewModel = WeakViewModel.Pin();
	if (const UModularRig* ModularRig = ViewModel.IsValid() ? ViewModel->GetModularRig() : nullptr)
	{
		Result = ModularRig->GetModularRigModel().Connections.FindTargetsFromConnector(InConnectorKey);
	}
	return Result;
}

void SModularRigHierarchyTreeView::ResolveConnectorTargets(const FRigElementKey& InConnectorKey, const TArray<FRigElementKey>& InTargets)
{
	FScopedTransaction Transaction(LOCTEXT("ModuleHierarchyResolveConnector", "Resolve Connector"));
	if (const TSharedPtr<FModularRigHierarchyViewModel> ViewModel = WeakViewModel.Pin())
	{
		ViewModel->ResolveConnector(InConnectorKey, InTargets);
	}
}

bool SModularRigHierarchyTreeView::SetArrayConnectorTarget(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex, const FRigElementKey& InNewTarget)
{
	if (!InNewTarget.IsValid())
	{
		return false;
	}

	if (!ArrayConnectorBlankRowStore)
	{
		return false;
	}

	const bool bIsPending = IsPendingArrayConnectorRow(InConnectorKey, InDisplayIndex);
	const int32 TargetIndex = GetArrayConnectorRowTargetIndex(InConnectorKey, InDisplayIndex);

	TArray<FRigElementKey> Targets = GetConnectorTargets(InConnectorKey);

	// A pending row inserts at TargetIndex, so its valid range includes Targets.Num() (append).
	const bool bIsValidTargetIndex = 
		Targets.IsValidIndex(TargetIndex) ||
		(bIsPending && TargetIndex == Targets.Num());
	if (!bIsValidTargetIndex)
	{
		return false;
	}

	// Re-resolving a row to the target it already holds changes nothing.
	const bool bIsRedundantEdit = !bIsPending && Targets[TargetIndex] == InNewTarget;
	if (bIsRedundantEdit)
	{
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("ResolveArrayConnectorTarget", "Resolve Connector Target"));

	if (bIsPending)
	{

		Targets.Insert(InNewTarget, TargetIndex);
		ArrayConnectorBlankRowStore->ForgetBlankRow(InConnectorKey, InDisplayIndex);
	}
	else
	{
		// Editing an existing entry.
		Targets[TargetIndex] = InNewTarget;
	}

	ResolveConnectorTargets(InConnectorKey, Targets);
	return true;
}

void SModularRigHierarchyTreeView::InsertArrayConnectorTarget(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex)
{
	if (!ArrayConnectorBlankRowStore)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("InsertArrayConnectorTarget", "Insert Connector Target"));
	ArrayConnectorBlankRowStore->InsertBlankRow(InConnectorKey, InDisplayIndex);
	RefreshTreeView();
}

void SModularRigHierarchyTreeView::RemoveArrayConnectorTarget(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex)
{
	if (!ArrayConnectorBlankRowStore)
	{
		return;
	}

	if (IsPendingArrayConnectorRow(InConnectorKey, InDisplayIndex))
	{
		const FScopedTransaction Transaction(LOCTEXT("RemoveArrayConnectorTarget", "Remove Connector Target"));
		ArrayConnectorBlankRowStore->UpdateForRemovedRow(InConnectorKey, InDisplayIndex);
		RefreshTreeView();
		return;
	}

	const int32 TargetIndex = GetArrayConnectorRowTargetIndex(InConnectorKey, InDisplayIndex);

	TArray<FRigElementKey> Targets = GetConnectorTargets(InConnectorKey);
	if (!Targets.IsValidIndex(TargetIndex))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("RemoveArrayConnectorTarget", "Remove Connector Target"));

	Targets.RemoveAt(TargetIndex);
	ArrayConnectorBlankRowStore->UpdateForRemovedRow(InConnectorKey, InDisplayIndex);
	ResolveConnectorTargets(InConnectorKey, Targets);
}

void SModularRigHierarchyTreeView::DuplicateArrayConnectorTarget(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex)
{
	if (!ArrayConnectorBlankRowStore)
	{
		return;
	}

	const int32 TargetIndex = GetArrayConnectorRowTargetIndex(InConnectorKey, InDisplayIndex);

	TArray<FRigElementKey> Targets = GetConnectorTargets(InConnectorKey);
	if (!Targets.IsValidIndex(TargetIndex))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DuplicateArrayConnectorTarget", "Duplicate Connector Target"));

	const FRigElementKey TargetToDuplicate = Targets[TargetIndex];
	Targets.Insert(TargetToDuplicate, TargetIndex + 1);
	ArrayConnectorBlankRowStore->UpdateForInsertedRow(InConnectorKey, InDisplayIndex + 1);
	ResolveConnectorTargets(InConnectorKey, Targets);
}

void SModularRigHierarchyTreeView::ClearArrayConnectorTarget(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex)
{
	if (!ArrayConnectorBlankRowStore)
	{
		return;
	}

	// An empty (pending) row has no committed target to clear.
	if (IsPendingArrayConnectorRow(InConnectorKey, InDisplayIndex))
	{
		return;
	}

	const int32 TargetIndex = GetArrayConnectorRowTargetIndex(InConnectorKey, InDisplayIndex);

	TArray<FRigElementKey> Targets = GetConnectorTargets(InConnectorKey);
	if (!Targets.IsValidIndex(TargetIndex))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("ClearArrayConnectorTarget", "Reset Connector Target"));

	Targets.RemoveAt(TargetIndex);
	ArrayConnectorBlankRowStore->MarkBlankRow(InConnectorKey, InDisplayIndex);
	ResolveConnectorTargets(InConnectorKey, Targets);
}

void SModularRigHierarchyTreeView::ClearArrayConnector(const FRigElementKey& InConnectorKey)
{
	if (!ArrayConnectorBlankRowStore)
	{
		return;
	}

	const TArray<FRigElementKey> Targets = GetConnectorTargets(InConnectorKey);
	const bool bHasPendingRows = GetPendingArrayConnectorRowCount(InConnectorKey) > 0;

	// Nothing to clear when the connector has neither a committed target nor an empty (pending) row.
	if (Targets.IsEmpty() &&
		!bHasPendingRows)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("ClearArrayConnector", "Clear Connector Targets"));
	ArrayConnectorBlankRowStore->ForgetAllBlankRows(InConnectorKey);

	if (!Targets.IsEmpty())
	{
		// Emptying the target array re-resolves to a disconnected connector, which rebuilds the tree.
		ResolveConnectorTargets(InConnectorKey, TArray<FRigElementKey>());
	}
	else
	{
		// No committed target changed, so nothing re-resolves the model. Refresh to drop the forgotten rows.
		RefreshTreeView();
	}
}

void SModularRigHierarchyTreeView::AddPendingArrayConnectorRow(const FRigElementKey& InConnectorKey)
{
	if (!ArrayConnectorBlankRowStore)
	{
		return;
	}

	const TSharedPtr<FModularRigHierarchyViewModel> ViewModel = WeakViewModel.Pin();
	const UModularRig* ModularRig = ViewModel.IsValid() ? ViewModel->GetModularRig() : nullptr;
	if (!ModularRig)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddPendingArrayConnectorRow", "Add Connector Target"));

	const int32 NumTargets = ModularRig->GetModularRigModel().Connections.FindTargetsFromConnector(InConnectorKey).Num();
	ArrayConnectorBlankRowStore->AppendBlankRow(InConnectorKey, NumTargets);

	// Expand the header so the added entry is visible.
	const FModularRigHierarchyTreeElementKey ArrayKey(FRigHierarchyModulePath(InConnectorKey.Name));
	if (const TSharedPtr<FModularRigHierarchyTreeElement> ConnectorRow = FindElement(ArrayKey))
	{
		SetItemExpansion(ConnectorRow, true);
	}

	RefreshTreeView();
}

void SModularRigHierarchyTreeView::OnArrayConnectorBlankRowsChanged()
{
	if (bIsRefreshingForBlankRows)
	{
		return;
	}

	TGuardValue<bool> RefreshGuard(bIsRefreshingForBlankRows, true);
	RefreshTreeView();
}

int32 SModularRigHierarchyTreeView::GetPendingArrayConnectorRowCount(const FRigElementKey& InConnectorKey) const
{
	return ArrayConnectorBlankRowStore ? ArrayConnectorBlankRowStore->GetBlankRowCount(InConnectorKey) : 0;
}

bool SModularRigHierarchyTreeView::IsPendingArrayConnectorRow(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex) const
{
	return ArrayConnectorBlankRowStore && ArrayConnectorBlankRowStore->IsBlankRow(InConnectorKey, InDisplayIndex);
}

int32 SModularRigHierarchyTreeView::GetArrayConnectorRowTargetIndex(const FRigElementKey& InConnectorKey, const int32 InDisplayIndex) const
{
	return ArrayConnectorBlankRowStore ? ArrayConnectorBlankRowStore->GetTargetIndexForRow(InConnectorKey, InDisplayIndex) : InDisplayIndex;
}

#undef LOCTEXT_NAMESPACE
