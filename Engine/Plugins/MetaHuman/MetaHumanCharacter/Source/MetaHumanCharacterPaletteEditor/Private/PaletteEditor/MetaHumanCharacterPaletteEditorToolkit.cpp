// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PaletteEditor/MetaHumanCharacterPaletteEditorToolkit.h"
#include "PaletteEditor/MetaHumanCharacterPaletteEditorViewportClient.h"
#include "PaletteEditor/SMetaHumanCharacterPaletteEditorViewport.h"
#include "PaletteEditor/MetaHumanCharacterPaletteAssetEditor.h"
#include "PaletteEditor/MetaHumanCharacterPaletteEditorCommands.h"
#include "MetaHumanCharacterPaletteEditorAnalytics.h"
#include "MetaHumanCharacterActorInterface.h"
#include "MetaHumanInstance.h"
#include "MetaHumanCharacterPaletteItemWrapper.h"
#include "MetaHumanCollection.h"
#include "MetaHumanCollectionPipeline.h"
#include "MetaHumanCollectionEditingSubsystem.h"
#include "MetaHumanCollectionEditingSession.h"
#include "MetaHumanCollectionSessionHandle.h"
#include "MetaHumanEditingSessionBase.h"
#include "MetaHumanInstanceEditingSession.h"
#include "MetaHumanInstanceSessionHandle.h"
#include "MetaHumanSessionHandleBase.h"
#include "MetaHumanCollectionEditorPipeline.h"
#include "MetaHumanCharacterPaletteEditorLog.h"

#include "AdvancedPreviewScene.h"
#include "AssetEditorModeManager.h"
#include "Editor/EditorEngine.h"
#include "EditorViewportTabContent.h"
#include "Framework/Docking/LayoutExtender.h"
#include "IDetailsView.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "IDetailTreeNode.h"
#include "PropertyHandle.h"
#endif
#include "Misc/App.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/ScopeExit.h"
#include "Containers/Ticker.h"
#include "Selection.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "ToolMenus.h"
#include "Dialog/SCustomDialog.h"
#include "Widgets/SCollectionItemTileView.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/AppStyle.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Logging/StructuredLog.h"

#define LOCTEXT_NAMESPACE "MetaHumanCharacterPaletteEditor"

static const FName PartsViewTabID("PartsView");
static const FName ItemDetailsTabID("ItemDetails");
static const FName ItemInstanceParametersTabID("ItemInstanceParameters");


namespace UE::MetaHuman::Private
{
	static const TCHAR* AssetEditorClientLabel = TEXT("Asset Editor");

	static void ShowFailureNotification(const FText& InMessage)
	{
		UE_LOGFMT(LogMetaHumanCharacterPaletteEditor, Error, "{Message}", InMessage.ToString());

		FNotificationInfo Info{ InMessage };
		Info.FadeInDuration = 0.1f;
		Info.FadeOutDuration = 3.0f;
		Info.ExpireDuration = 5.0f;
		Info.bFireAndForget = true;
		Info.bUseThrobber = false;
		Info.bUseSuccessFailIcons = true;
		Info.bUseLargeFont = true;

		TSharedPtr<SNotificationItem> NotificationItem = FSlateNotificationManager::Get().AddNotification(Info);
		if (NotificationItem)
		{
			NotificationItem->SetCompletionState(SNotificationItem::CS_Fail);
			NotificationItem->ExpireAndFadeout();
		}
	}

	/**
	 * Asks whether Apply may go ahead despite an undo conflict. Unattended, nobody can be asked, so the
	 * conflict is reported and Apply doesn't go ahead.
	 */
	static bool ConfirmApplyDespiteUndoConflict(bool bRetiredStagingGraph, const FString& AssetName)
	{
		const FText Message = bRetiredStagingGraph
			? LOCTEXT("ApplyRetiredGraphConflictMessage",
				"An Undo or Redo changed an earlier version of the staged edits, so that change is not part of what will be applied.\n\n"
				"Applying commits the staged edits as they are now.")
			: LOCTEXT("ApplyCommittedUndoConflictMessage",
				"The committed asset was changed by an Undo or Redo after these edits were staged.\n\n"
				"Applying replaces that change with the staged edits.");
		if (FApp::IsUnattended())
		{
			ShowFailureNotification(Message);
			return false;
		}

		TSharedRef<SCustomDialog> Dialog = SNew(SCustomDialog)
			.Title(FText::Format(LOCTEXT("ApplyDespiteUndoConflictTitleFmt", "Apply Anyway? -- {0}"), FText::FromString(AssetName)))
			.Content()
			[
				SNew(STextBlock)
				.Text(Message)
				.AutoWrapText(true)
			]
			.Buttons({
				SCustomDialog::FButton(LOCTEXT("ApplyDespiteUndoConflict", "Apply anyway")),
				SCustomDialog::FButton(LOCTEXT("CancelApplyDespiteUndoConflict", "Cancel"))
					.SetPrimary(true)
					.SetButtonRole(SCustomDialog::EButtonRole::Cancel)
					.SetFocus()
			});

		// ShowModal returns the index of the button pressed, or -1 if the window was closed
		return Dialog->ShowModal() == 0;
	}
}


FMetaHumanCharacterPaletteEditorToolkit::FMetaHumanCharacterPaletteEditorToolkit(UMetaHumanCharacterPaletteAssetEditor* InOwningAssetEditor)
	: FBaseAssetToolkit{ InOwningAssetEditor }
{
	ItemWrapper = TStrongObjectPtr(NewObject<UMetaHumanCharacterPaletteItemWrapper>());
	InstanceParameterWrapper = TStrongObjectPtr(NewObject<UMetaHumanPaletteEditorCollectionInstanceParameters>());

	StandaloneDefaultLayout = FTabManager::NewLayout(TEXT("MetaHumanCharacterPaletteEditorLayout_3"))
		->AddArea
		(
			FTabManager::NewPrimaryArea()
			->SetOrientation(Orient_Vertical)
			->Split
			(
				FTabManager::NewSplitter()->SetOrientation(Orient_Horizontal)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.2f)
					->AddTab(PartsViewTabID, ETabState::OpenedTab)
					->SetExtensionId("PartsView")
					->SetHideTabWell(true)
				)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.5f)
					->AddTab(ViewportTabID, ETabState::OpenedTab)
					->SetExtensionId(TEXT("ViewportArea"))
					->SetHideTabWell(true)
				)
				->Split
				(
					FTabManager::NewSplitter()->SetOrientation(Orient_Vertical)
					->Split
					(
						FTabManager::NewStack()
						->SetSizeCoefficient(0.5f)
						->AddTab(ItemDetailsTabID, ETabState::OpenedTab)
						->SetExtensionId(TEXT("ItemDetailsArea"))
					)
					->Split
					(
						FTabManager::NewStack()
						->SetSizeCoefficient(0.5f)
						->AddTab(ItemInstanceParametersTabID, ETabState::OpenedTab)
						->SetExtensionId(TEXT("ItemInstanceParametersArea"))
					)
					->Split
					(
						FTabManager::NewStack()
						->SetSizeCoefficient(0.5f)
						->AddTab(DetailsTabID, ETabState::OpenedTab)
						->SetExtensionId(TEXT("DetailsArea"))
					)
				)
			)
		);

	LayoutExtender = MakeShared<FLayoutExtender>();

	PreviewScene = MakeUnique<FAdvancedPreviewScene>(FPreviewScene::ConstructionValues{});

	UMetaHumanCharacterPaletteAssetEditor* Editor = GetMutableCharacterEditor();

	if (Editor->IsCollectionEditable())
	{
		CollectionSessionHandle = TStrongObjectPtr(GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>()->OpenCollectionSessionHandle(
			Editor->GetMetaHumanCollection(), EMetaHumanSessionClientKind::Interactive, UE::MetaHuman::Private::AssetEditorClientLabel));
		check(CollectionSessionHandle.IsValid());
		CollectionEditingSession = TStrongObjectPtr(CollectionSessionHandle->GetSession());
		PreviewCollection = TStrongObjectPtr(CollectionEditingSession->GetStagedCollection());
		PreviewInstance = TStrongObjectPtr(CollectionEditingSession->GetStagedInstance());
		LastPresentedPipeline = PreviewCollection->GetMutablePipeline();
		bPreviewCollectionNeedsBuild = true;

		// Never auto-apply instance edits to a Collection. They have to be applied along with the 
		// rest of the Collection edits, if any.
		//
		// This is because it's confusing to have two different kinds of Apply operation on the
		// Collection editor (one for the Collection and one for its default Instance), and you 
		// wouldn't want to auto-apply Collection edits, because it triggers a Production build
		// of the Collection, which can take a while.
		bShouldAutoApplyInstanceEdits = false;
	}

	if (!Editor->IsCollectionEditable())
	{
		InstanceSessionHandle = TStrongObjectPtr(GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>()->OpenInstanceSessionHandle(
			Editor->GetMetaHumanInstance(), EMetaHumanSessionClientKind::Interactive, UE::MetaHuman::Private::AssetEditorClientLabel));
		check(InstanceSessionHandle.IsValid());
		InstanceEditingSession = TStrongObjectPtr(InstanceSessionHandle->GetSession());
		PreviewInstance = TStrongObjectPtr(InstanceEditingSession->GetStagedInstance());
	}
}

FMetaHumanCharacterPaletteEditorToolkit::~FMetaHumanCharacterPaletteEditorToolkit()
{
	if (PreviewCollection.IsValid())
	{
		PreviewCollection->OnPipelineChanged.RemoveAll(this);
		PreviewCollection->OnCollectionBuilt.RemoveAll(this);
	}
	if (UMetaHumanCharacterPaletteAssetEditor* Editor = GetMutableCharacterEditor())
	{
		if (UMetaHumanCollection* Collection = Editor->GetMetaHumanCollection())
		{
			Collection->OnCollectionBuilt.RemoveAll(this);
		}
	}
	if (CollectionEditingSession.IsValid())
	{
		CollectionEditingSession->OnSessionChanged.RemoveAll(this);
		CollectionEditingSession->OnChangesApplied.RemoveAll(this);
		CollectionEditingSession->OnDirectSettingsChanged.RemoveAll(this);
		CollectionEditingSession->OnCollectionBuildInvalidated.RemoveAll(this);
		CollectionEditingSession->OnInstanceChanged.RemoveAll(this);
		CollectionEditingSession->OnItemKeyChanged.RemoveAll(this);
	}
	if (InstanceEditingSession.IsValid())
	{
		InstanceEditingSession->OnSessionChanged.RemoveAll(this);
		InstanceEditingSession->OnChangesApplied.RemoveAll(this);
	}
	// Releases the session if no other client uses it and it has no unapplied edits.
	if (CollectionSessionHandle.IsValid())
	{
		CollectionSessionHandle->Close();
	}
	if (InstanceSessionHandle.IsValid())
	{
		InstanceSessionHandle->Close();
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FBaseAssetToolkit::RegisterTabSpawners(InTabManager);

	InTabManager->RegisterTabSpawner(PartsViewTabID, FOnSpawnTab::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::SpawnTab_PartsView))
		.SetDisplayName(LOCTEXT("PartsViewTab", "Items"));

	InTabManager->RegisterTabSpawner(ItemInstanceParametersTabID, FOnSpawnTab::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::SpawnTab_ItemInstanceParameters))
		.SetDisplayName(LOCTEXT("ItemInstanceParametersTab", "Instance Params"));

	if (GetCharacterEditor()->IsCollectionEditable())
	{
		// This tab edits build parameters of a part, so is only visible if the Character is editable
		InTabManager->RegisterTabSpawner(ItemDetailsTabID, FOnSpawnTab::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::SpawnTab_ItemDetails))
			.SetDisplayName(LOCTEXT("ItemDetailsTab", "Item Details"));
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FBaseAssetToolkit::UnregisterTabSpawners(InTabManager);

	InTabManager->UnregisterTabSpawner(PartsViewTabID);
	if (GetCharacterEditor()->IsCollectionEditable())
	{
		InTabManager->UnregisterTabSpawner(ItemDetailsTabID);
	}
}

TSharedRef<SDockTab> FMetaHumanCharacterPaletteEditorToolkit::SpawnTab_PartsView(const FSpawnTabArgs& Args)
{
	check(PreviewInstance.IsValid());

	return SNew(SDockTab)
		.Label(LOCTEXT("PartsViewTab", "Items"))
		.ToolTipText(LOCTEXT("PartsViewTabTooltip", "Shows the items currently in this Collection"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
				.Padding(8.0f, 4.0f)
				.Visibility_Lambda([this]()
				{
					return GetScriptClientsBannerText().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
				})
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							return GetScriptClientsBannerText();
						})
						.AutoWrapText(true)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(8.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SButton)
						.Text(LOCTEXT("DismissScriptClients", "Dismiss"))
						.ToolTipText(LOCTEXT("DismissScriptClientsTooltip", "Disconnect the agent from this asset. Its edits stay staged; you can still apply or discard them."))
						.Visibility_Lambda([this]()
						{
							return HasActiveScriptClientsWithChanges() ? EVisibility::Visible : EVisibility::Collapsed;
						})
						.OnClicked_Lambda([this]()
						{
							DismissScriptClients();
							return FReply::Handled();
						})
					]
				]
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(PartsViewWidget, SCollectionItemTileView)
				.MetaHumanInstance(PreviewInstance.Get())
				.MetaHumanCollection(PreviewCollection.Get())
				.OnSelectionChanged(this, &FMetaHumanCharacterPaletteEditorToolkit::OnPartsViewSelectionChanged)
				.OnMouseButtonDoubleClick(this, &FMetaHumanCharacterPaletteEditorToolkit::OnPartsViewDoubleClick)
				.IsCollectionEditable(GetCharacterEditor()->IsCollectionEditable())
				.CollectionSessionHandle(CollectionSessionHandle.Get())
				.OnCollectionModified(this, &FMetaHumanCharacterPaletteEditorToolkit::OnCollectionModified)
				.OnInstanceModified(this, &FMetaHumanCharacterPaletteEditorToolkit::OnDeferredInstanceSelectionModified)
			]
		];
}

UMetaHumanEditingSessionBase* FMetaHumanCharacterPaletteEditorToolkit::GetEditingSession() const
{
	if (CollectionEditingSession.IsValid())
	{
		return CollectionEditingSession.Get();
	}
	return InstanceEditingSession.Get();
}

bool FMetaHumanCharacterPaletteEditorToolkit::HasActiveScriptClientsWithChanges() const
{
	const UMetaHumanEditingSessionBase* Session = GetEditingSession();
	return Session && !Session->GetActiveScriptClientsWithChanges().IsEmpty();
}

FText FMetaHumanCharacterPaletteEditorToolkit::GetScriptClientsBannerText() const
{
	const UMetaHumanEditingSessionBase* Session = GetEditingSession();
	if (!Session || !Session->IsActive())
	{
		return FText::GetEmpty();
	}

	const TArray<FString> ActiveClients = Session->GetActiveScriptClientsWithChanges();
	if (!ActiveClients.IsEmpty())
	{
		int32 ChangeCount = 0;
		for (const FString& Client : ActiveClients)
		{
			ChangeCount += Session->GetChangeCount(Client);
		}
		return FText::Format(LOCTEXT("ActiveScriptClientsBannerFmt", "{0} is working on this asset and has made {1} {1}|plural(one=change,other=changes) that aren't applied yet."),
			FText::FromString(FString::Join(ActiveClients, TEXT(", "))), ChangeCount);
	}

	const TArray<FString> DepartedClients = Session->GetDepartedScriptClientsWithChanges();
	if (!DepartedClients.IsEmpty() && Session->HasAnyUnappliedEdits())
	{
		return FText::Format(LOCTEXT("DepartedScriptClientsBannerFmt", "Edits by {0} are waiting for review. Apply or discard them."),
			FText::FromString(FString::Join(DepartedClients, TEXT(", "))));
	}
	return FText::GetEmpty();
}

void FMetaHumanCharacterPaletteEditorToolkit::DismissScriptClients()
{
	if (UMetaHumanEditingSessionBase* Session = GetEditingSession())
	{
		Session->CloseScriptHandles(LOCTEXT("DismissedReason", "the user dismissed it in the asset editor"));
	}
}

TSharedRef<SDockTab> FMetaHumanCharacterPaletteEditorToolkit::SpawnTab_ItemDetails(const FSpawnTabArgs& Args)
{
	if (!ItemDetailsView.IsValid())
	{
		ItemDetailsView = CreateDetailsView();
		ItemDetailsView->OnFinishedChangingProperties().AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnFinishedChangingItemProperties);
	}

	return SNew(SDockTab)
		.Label(LOCTEXT("ItemDetailsTab", "Item Details"))
		.ToolTipText(LOCTEXT("ItemDetailsTabTooltip", "The details of the currently selected item in the Items view"))
		[
			ItemDetailsView.ToSharedRef()
		];
}

TSharedRef<SDockTab> FMetaHumanCharacterPaletteEditorToolkit::SpawnTab_ItemInstanceParameters(const FSpawnTabArgs& Args)
{
	if (!ItemInstanceParametersDetailsView.IsValid())
	{
		ItemInstanceParametersDetailsView = CreateDetailsView();
		ItemInstanceParametersDetailsView->OnFinishedChangingProperties().AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnFinishedChangingInstanceParameters);
	}

	return SNew(SDockTab)
		.Label(LOCTEXT("ItemInstanceParametersTab", "Instance Params"))
		.ToolTipText(LOCTEXT("ItemInstanceParametersTabTooltip", "The Instance Parameters for the currently selected item in the Items view"))
		[
			ItemInstanceParametersDetailsView.ToSharedRef()
		];
}

void FMetaHumanCharacterPaletteEditorToolkit::OnPartsViewSelectionChanged(TSharedPtr<FMetaHumanCharacterPaletteItem> NewSelectedItem, ESelectInfo::Type SelectInfo)
{
	if (NewSelectedItem.IsValid())
	{
		ItemWrapper->Item = *NewSelectedItem;

		if (ItemDetailsView)
		{
			const bool bForceRefresh = true;
			ItemDetailsView->SetObject(ItemWrapper.Get(), bForceRefresh);
		}
	}
	else
	{
		if (ItemDetailsView)
		{
			ItemDetailsView->SetObject(nullptr);
		}
	}

	CurrentlySelectedItem = NewSelectedItem;
	CurrentlySelectedItemKey = NewSelectedItem ? NewSelectedItem->GetItemKey() : FMetaHumanPaletteItemKey();
}

void FMetaHumanCharacterPaletteEditorToolkit::OnPartsViewDoubleClick(TSharedPtr<FMetaHumanCharacterPaletteItem> Item, FName SlotName)
{
	if (SlotName == NAME_None)
	{
		return;
	}

	// If Item is null, the slot selection will be cleared
	const FMetaHumanPaletteItemKey NewItemKey = Item.IsValid() ? Item->GetItemKey() : FMetaHumanPaletteItemKey();

	{
		const FScopedTransaction Transaction(LOCTEXT("SelectInstanceItemTransaction", "Change MetaHuman Instance selection"));
		PreviewInstance->ClearAssemblyOutput();
		// With Auto Apply, the transaction records the staged Instance, the committed Instance and the
		// session's state together, so one Undo restores all three.
		PreviewInstance->Modify();
		PreviewInstance->SetSingleSlotSelection(SlotName, NewItemKey);
		MarkSessionInstanceEdited();
		if (bShouldAutoApplyInstanceEdits)
		{
			ApplyEditsToAsset();
		}
	}

	if (PartsViewWidget.IsValid())
	{
		PartsViewWidget->InvalidateSelectableState();
	}

	if (!ShouldBuildAllItemsOnEdit())
	{
		// Selected item has changed, so need to rebuild
		bPreviewCollectionNeedsBuild = true;
	}

	UpdatePreview();
}

void FMetaHumanCharacterPaletteEditorToolkit::OnFinishedChangingItemProperties(const FPropertyChangedEvent& Event)
{
	if (!CurrentlySelectedItem.IsValid()
		|| !GetCharacterEditor()->IsCollectionEditable())
	{
		return;
	}

	check(PreviewCollection.IsValid());

	const FMetaHumanPaletteItemKey NewItemKey = ItemWrapper->Item.GetItemKey();
	const bool bKeyChanged = NewItemKey != CurrentlySelectedItemKey;
	const bool bKeyConflicts = bKeyChanged && PreviewCollection->ContainsItem(NewItemKey);

	if (bKeyConflicts)
	{
		// The user has modified the item such that its key collides with another item in the
		// collection. How we recover depends on which property they touched:
		//
		//   * Variation: the user explicitly chose a value, so respect their intent. Reject the
		//     edit and explain why.
		//   * WardrobeItem.PrincipalAsset (or any other Wardrobe-Item-internal property): the
		//     conflict is incidental, so silently permute Variation to keep the key unique.
		//   * Ambiguous (no MemberProperty supplied, e.g. some undo paths): default to rejection
		//     rather than silently overwriting whatever the user just did.
		const FName MemberPropertyName = Event.MemberProperty ? Event.MemberProperty->GetFName() : NAME_None;
		const FName VariationPropertyName = GET_MEMBER_NAME_CHECKED(FMetaHumanCharacterPaletteItem, Variation);
		const FName WardrobeItemPropertyName = GET_MEMBER_NAME_CHECKED(FMetaHumanCharacterPaletteItem, WardrobeItem);

		const bool bShouldAutoPermute = (MemberPropertyName == WardrobeItemPropertyName);

		if (!bShouldAutoPermute)
		{
			const bool bIsVariationEdit = (MemberPropertyName == VariationPropertyName);
			const FName AttemptedVariation = ItemWrapper->Item.Variation;

			// Revert the wrapper to the pre-edit state so the details panel reflects reality.
			ItemWrapper->Item = *CurrentlySelectedItem;

			if (ItemDetailsView.IsValid())
			{
				const bool bForceRefresh = true;
				ItemDetailsView->SetObject(ItemWrapper.Get(), bForceRefresh);
			}

			const FText DialogTitle = bIsVariationEdit
				? LOCTEXT("VariationConflictTitle", "Variation Already In Use")
				: LOCTEXT("ItemKeyConflictTitle", "Item Key Already In Use");

			const FText DialogMessage = bIsVariationEdit
				? FText::Format(
					LOCTEXT(
						"VariationConflictMessage",
						"Another item in this Collection already uses the Variation \"{0}\" for this Wardrobe Item.\n\nEach (Wardrobe Item, Variation) pair must be unique. Pick a different Variation."),
					FText::FromName(AttemptedVariation))
				: LOCTEXT(
					"ItemKeyConflictMessage",
					"This change would make the item's key collide with another item in this Collection.\n\nThe edit was reverted. Try a different value.");

			TSharedRef<SCustomDialog> Dialog = SNew(SCustomDialog)
				.Title(DialogTitle)
				.Content()
				[
					SNew(STextBlock)
					.Text(DialogMessage)
					.AutoWrapText(true)
				]
				.Buttons({
					SCustomDialog::FButton(LOCTEXT("ItemKeyConflictOK", "OK"))
						.SetPrimary(true)
						.SetButtonRole(SCustomDialog::EButtonRole::Confirm)
						.SetFocus()
				});

			Dialog->ShowModal();
			return;
		}

		// Auto-permute for non-Variation edits.
		ItemWrapper->Item.Variation = PreviewCollection->GenerateUniqueVariationName(ItemWrapper->Item.GetItemKey());
		check(!PreviewCollection->ContainsItem(ItemWrapper->Item.GetItemKey()));

		if (ItemDetailsView.IsValid())
		{
			// Refresh so the user sees the new Variation we picked for them.
			const bool bForceRefresh = true;
			ItemDetailsView->SetObject(ItemWrapper.Get(), bForceRefresh);
		}
	}

	// Save off the key so that we can update CurrentlySelectedItemKey before calling 
	// updating the session, in case that call triggers another function on this object.
	//
	// This ensures that CurrentlySelectedItem and CurrentlySelectedItemKey are guaranteed to be in
	// sync when any function is called.
	const FMetaHumanPaletteItemKey OldItemKey = CurrentlySelectedItemKey;

	// Copy property values from wrapper object back to actual selected item
	*CurrentlySelectedItem = ItemWrapper->Item;
	CurrentlySelectedItemKey = ItemWrapper->Item.GetItemKey();

	// Item Details only exist in the Collection editor, which always has a session.
	check(CollectionEditingSession.IsValid());

	// Details ends its property transaction before this callback; transact the authoritative write separately.
	const FScopedTransaction Transaction(LOCTEXT("EditCollectionItemTransaction", "Edit Collection item"));
	CollectionSessionHandle->UpdateItem(OldItemKey, ItemWrapper->Item);
}

void FMetaHumanCharacterPaletteEditorToolkit::OnFinishedChangingInstanceParameters(const FPropertyChangedEvent& Event)
{
	TMap<FPropertyChangeEventContainerKey, int32> ArrayIndicesPerObject;
	if (!Event.GetArrayIndicesPerObject(0, ArrayIndicesPerObject))
	{
		// TODO: log
		return;
	}

	const FProperty* ItemsProp = FindFProperty<FProperty>(UMetaHumanPaletteEditorCollectionInstanceParameters::StaticClass(), GET_MEMBER_NAME_CHECKED(UMetaHumanPaletteEditorCollectionInstanceParameters, UMetaHumanPaletteEditorCollectionInstanceParameters_Items));
	const int32* ArrayIndexPtr = ItemsProp ? ArrayIndicesPerObject.Find(FPropertyChangeEventContainerKey(ItemsProp)) : nullptr;
	if (!ArrayIndexPtr)
	{
		// TODO: log
		return;
	}

	if (!InstanceParameterWrapper->UMetaHumanPaletteEditorCollectionInstanceParameters_Items.IsValidIndex(*ArrayIndexPtr))
	{
		// TODO: log
		return;
	}

	const FMetaHumanPaletteEditorItemInstanceParameters& EditedParameters = InstanceParameterWrapper->UMetaHumanPaletteEditorCollectionInstanceParameters_Items[*ArrayIndexPtr];
	
	const bool bAutoApply = !IsCollectionEditable() && bShouldAutoApplyInstanceEdits;
	EMetaHumanInstanceParameterOverrideResult OverrideResult;
	{
		// These controls already contain the edit; session echoes must not recreate an active picker.
		TGuardValue<bool> SessionNotificationGuard(bApplyingSharedSession, true);
		const FScopedTransaction Transaction(LOCTEXT("EditInstanceParametersTransaction", "Edit MetaHuman Instance parameters"));
		PreviewInstance->Modify();
		// TODO: Override only the property that has changed
		OverrideResult = PreviewInstance->OverrideInstanceParameters(EditedParameters.ItemPath, EditedParameters.InstanceParameters);
		MarkSessionInstanceEdited();

		if (bAutoApply)
		{
			ApplyEditsToAsset();
		}
	}

	if (EnumHasAnyFlags(OverrideResult, EMetaHumanInstanceParameterOverrideResult::ReassemblyRequiredToApplyNewParameters))
	{
		UpdatePreview();
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::ScheduleSharedCollectionRefresh()
{
	if (bSharedCollectionRefreshScheduled)
	{
		return;
	}
	bSharedCollectionRefreshScheduled = true;
	TWeakPtr<FMetaHumanCharacterPaletteEditorToolkit> WeakToolkit = SharedThis(this);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakToolkit](float)
	{
		if (TSharedPtr<FMetaHumanCharacterPaletteEditorToolkit> Toolkit = WeakToolkit.Pin())
		{
			Toolkit->bSharedCollectionRefreshScheduled = false;
			Toolkit->RefreshSharedCollectionPresentation();
		}
		return false;
	}));
}

void FMetaHumanCharacterPaletteEditorToolkit::RefreshSharedCollectionPresentation()
{
	if (IsCollectionEditable() && PreviewCollection.IsValid())
	{
		UMetaHumanCollectionPipeline* Pipeline = PreviewCollection->GetMutablePipeline();
		const bool bPipelineChanged = LastPresentedPipeline.Get() != Pipeline;
		LastPresentedPipeline = Pipeline;
		if (bSharedCollectionItemsNeedRefresh || bPipelineChanged)
		{
			// Rebuilding tiles replaces their item pointers. Clear stale details first.
			if (ItemDetailsView.IsValid())
			{
				ItemDetailsView->SetObject(nullptr);
			}
			if (bPipelineChanged)
			{
				ClearInstanceParameterDetails();
			}
			CurrentlySelectedItem.Reset();
			CurrentlySelectedItemKey = FMetaHumanPaletteItemKey();
			if (PartsViewWidget.IsValid())
			{
				PartsViewWidget->Refresh(bSharedCollectionRefreshPreserveSelection);
			}
			RefreshInstanceParameterDisplayNames();
		}
		if (bSharedCollectionDetailsNeedRefresh || bPipelineChanged)
		{
			if (DetailsView.IsValid())
			{
				DetailsView->ForceRefresh();
			}
		}
	}
	else if (PartsViewWidget.IsValid())
	{
		PartsViewWidget->InvalidateSelectableState();
	}
	bSharedCollectionItemsNeedRefresh = false;
	bSharedCollectionRefreshPreserveSelection = false;
	bSharedCollectionDetailsNeedRefresh = false;
	const bool bRefreshPreview = bSharedPreviewNeedsRefresh;
	bSharedPreviewNeedsRefresh = false;
	if (bRefreshPreview)
	{
		UpdatePreview();
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionBuildInvalidated()
{
	if (!bApplyingSharedSession)
	{
		bPreviewCollectionNeedsBuild = true;
		bSharedPreviewNeedsRefresh = true;
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionInstanceChanged()
{
	if (!bApplyingSharedSession)
	{
		bSharedPreviewNeedsRefresh = true;
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionItemKeyChanged(const FMetaHumanPaletteItemKey& OldKey, const FMetaHumanPaletteItemKey& NewKey)
{
	if (PartsViewWidget.IsValid())
	{
		PartsViewWidget->RemapSelectedItemKey(OldKey, NewKey);
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionSessionChanged()
{
	if (bApplyingSharedSession || !CollectionEditingSession.IsValid())
	{
		return;
	}
	// Also refresh without pending edits: an Undo can return the Collection to its committed state.
	bSharedCollectionItemsNeedRefresh = true;
	bSharedCollectionRefreshPreserveSelection = true;
	bSharedCollectionDetailsNeedRefresh = true;
	ScheduleSharedCollectionRefresh();
}

void FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionChangesApplied(bool bStagedCollectionReplaced)
{
	if (bStagedCollectionReplaced)
	{
		bPreviewCollectionNeedsBuild = true;
	}
	bSharedPreviewNeedsRefresh = true;
	bSharedCollectionItemsNeedRefresh = true;
	bSharedCollectionRefreshPreserveSelection = true;
	bSharedCollectionDetailsNeedRefresh = true;
	ScheduleSharedCollectionRefresh();
}

void FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionDirectSettingsChanged()
{
	TWeakPtr<FMetaHumanCharacterPaletteEditorToolkit> WeakToolkit = SharedThis(this);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakToolkit](float)
	{
		if (TSharedPtr<FMetaHumanCharacterPaletteEditorToolkit> Toolkit = WeakToolkit.Pin())
		{
			if (Toolkit->DetailsView.IsValid())
			{
				Toolkit->DetailsView->ForceRefresh();
			}
		}
		return false;
	}));
}

void FMetaHumanCharacterPaletteEditorToolkit::OnSharedInstanceSessionChanged()
{
	if (bApplyingSharedSession)
	{
		return;
	}
	bSharedPreviewNeedsRefresh = true;
	ScheduleSharedCollectionRefresh();

	// Auto Apply covers the user's edits made outside this editor too, e.g. Replace Item. The editor applies
	// its own edits itself, and edits by agents wait for review. Applying synchronously keeps the edit and
	// the Apply in the caller's transaction, so one Undo reverts both.
	const UMetaHumanSessionHandleBase* EditingHandle = InstanceEditingSession.IsValid() ? InstanceEditingSession->GetHandleUsedThisFrame() : nullptr;
	if (bShouldAutoApplyInstanceEdits
		&& EditingHandle
		&& EditingHandle != InstanceSessionHandle.Get()
		&& EditingHandle->GetClientKind() == EMetaHumanSessionClientKind::Interactive
		&& InstanceEditingSession->HasUnappliedEdits())
	{
		ApplyEditsToAsset();
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::OnSharedInstanceChangesApplied()
{
	bSharedPreviewNeedsRefresh = true;
	ScheduleSharedCollectionRefresh();
}

void FMetaHumanCharacterPaletteEditorToolkit::MarkSessionInstanceEdited()
{
	if (CollectionEditingSession.IsValid())
	{
		CollectionSessionHandle->NotifyStagedInstanceModified();
	}
	if (InstanceEditingSession.IsValid())
	{
		InstanceSessionHandle->NotifyStagedInstanceModified();
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::OnDeferredInstanceSelectionModified()
{
	MarkSessionInstanceEdited();
	ScheduleSharedCollectionRefresh();
}

void FMetaHumanCharacterPaletteEditorToolkit::OnCollectionModified()
{
	bSharedCollectionItemsNeedRefresh = true;
	bPreviewCollectionNeedsBuild = true;

	UpdatePreview();
}

void FMetaHumanCharacterPaletteEditorToolkit::OnFinishedChangingCollectionProperties(const FPropertyChangedEvent& Event)
{
	if (UMetaHumanCollectionEditingSession::IsDirectCollectionSetting(Event.MemberProperty))
	{
		return;
	}

	// The subsystem's property-change hook has already marked the session.
	bPreviewCollectionNeedsBuild = true;
	UpdatePreview();
}

AssetEditorViewportFactoryFunction FMetaHumanCharacterPaletteEditorToolkit::GetViewportDelegate()
{
	AssetEditorViewportFactoryFunction ViewportDelegateFunction = [this](FAssetEditorViewportConstructionArgs InArgs)
	{
		return SNew(SMetaHumanCharacterPaletteEditorViewport, InArgs)
			.EditorViewportClient(ViewportClient);
	};

	return ViewportDelegateFunction;
}

TSharedPtr<FEditorViewportClient> FMetaHumanCharacterPaletteEditorToolkit::CreateEditorViewportClient() const
{
	return MakeShared<FMetaHumanCharacterPaletteViewportClient>(EditorModeManager.Get(), PreviewScene.Get());
}

TSharedRef<IDetailsView> FMetaHumanCharacterPaletteEditorToolkit::CreateDetailsView()
{
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewArgs.bHideSelectionTip = true;
	// Use Automatic visibility for EditDefaultsOnly properties so that they are hidden when editing 
	// a Collection's pipeline properties.
	DetailsViewArgs.DefaultsOnlyVisibility = EEditDefaultsOnlyNodeVisibility::Automatic;
	return PropertyEditorModule.CreateDetailView(DetailsViewArgs);
}

void FMetaHumanCharacterPaletteEditorToolkit::RegisterToolbar()
{
	ToolkitCommands->MapAction(
		FMetaHumanCharacterPaletteEditorCommands::Get().Apply,
		FExecuteAction::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::ApplyEditsToAsset),
		FCanExecuteAction::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::IsApplyButtonEnabled));

	ToolkitCommands->MapAction(
		FMetaHumanCharacterPaletteEditorCommands::Get().AutoApplyInstanceEdits,
		FExecuteAction::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::ToggleAutoApplyInstanceEdits),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::ShouldAutoApplyInstanceEdits),
		FIsActionButtonVisible::CreateSPLambda(this, [this](){ return !IsCollectionEditable(); }));

	ToolkitCommands->MapAction(
		FMetaHumanCharacterPaletteEditorCommands::Get().RebuildProduction,
		FExecuteAction::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::BuildForProduction),
		FCanExecuteAction::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::ShouldViewportShowProductionBuild),
		FIsActionChecked(),
		FIsActionButtonVisible::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::IsCollectionEditable));

	ToolkitCommands->MapAction(
		FMetaHumanCharacterPaletteEditorCommands::Get().AutoBuildPreview,
		FExecuteAction::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::ToggleAutoBuildForPreview),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::IsAutoBuildForPreviewEnabled),
		FIsActionButtonVisible::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::IsCollectionEditable));

	ToolkitCommands->MapAction(
		FMetaHumanCharacterPaletteEditorCommands::Get().BuildAllItemsOnEdit,
		FExecuteAction::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::ToggleBuildAllItemsOnEdit),
		FCanExecuteAction::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::IsAutoBuildForPreviewEnabled),
		FIsActionChecked::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::ShouldBuildAllItemsOnEdit),
		FIsActionButtonVisible::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::IsCollectionEditable));

	ToolkitCommands->MapAction(
		FMetaHumanCharacterPaletteEditorCommands::Get().ClearBuildCache,
		FExecuteAction::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::ClearBuildCache),
		FCanExecuteAction(),
		FIsActionChecked(),
		FIsActionButtonVisible::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::IsCollectionEditable));

	FName ParentToolbarName;
	const FName ToolbarName = GetToolMenuToolbarName(ParentToolbarName);
	UToolMenu* AssetToolbar = UToolMenus::Get()->ExtendMenu(ToolbarName);
	FToolMenuSection& Section = AssetToolbar->FindOrAddSection(TEXT("Asset"));

	Section.AddEntry(FToolMenuEntry::InitToolBarButton(FMetaHumanCharacterPaletteEditorCommands::Get().Apply));
	Section.AddEntry(FToolMenuEntry::InitToolBarButton(FMetaHumanCharacterPaletteEditorCommands::Get().AutoApplyInstanceEdits));
	Section.AddEntry(FToolMenuEntry::InitToolBarButton(FMetaHumanCharacterPaletteEditorCommands::Get().RebuildProduction));
	Section.AddEntry(FToolMenuEntry::InitToolBarButton(FMetaHumanCharacterPaletteEditorCommands::Get().AutoBuildPreview));
	Section.AddEntry(FToolMenuEntry::InitToolBarButton(FMetaHumanCharacterPaletteEditorCommands::Get().BuildAllItemsOnEdit));
	Section.AddEntry(FToolMenuEntry::InitToolBarButton(FMetaHumanCharacterPaletteEditorCommands::Get().ClearBuildCache));
}

void FMetaHumanCharacterPaletteEditorToolkit::PostInitAssetEditor()
{
	if (CollectionEditingSession.IsValid())
	{
		CollectionEditingSession->OnSessionChanged.AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionSessionChanged);
		CollectionEditingSession->OnChangesApplied.AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionChangesApplied);
		CollectionEditingSession->OnDirectSettingsChanged.AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionDirectSettingsChanged);
		CollectionEditingSession->OnCollectionBuildInvalidated.AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionBuildInvalidated);
		CollectionEditingSession->OnInstanceChanged.AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionInstanceChanged);
		CollectionEditingSession->OnItemKeyChanged.AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnSharedCollectionItemKeyChanged);
	}
	if (InstanceEditingSession.IsValid())
	{
		InstanceEditingSession->OnSessionChanged.AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnSharedInstanceSessionChanged);
		InstanceEditingSession->OnChangesApplied.AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnSharedInstanceChangesApplied);
	}
	UpdatePreview();

	// When editing a Collection, listen for property changes on the base Details view so we can
	// mark the collection as having unapplied edits when pipeline properties are modified.
	if (IsCollectionEditable())
	{
		DetailsView->OnFinishedChangingProperties().AddSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnFinishedChangingCollectionProperties);
	}

	// When the pipeline on the preview collection changes (e.g. pipeline swapped or specification
	// updated), refresh the items view to rebuild slot filter buttons and items from the new 
	// specification.
	if (PreviewCollection.IsValid())
	{
		PreviewCollection->OnPipelineChanged.AddSPLambda(this, [this]()
		{
			bPreviewCollectionNeedsBuild = true;
			bSharedCollectionItemsNeedRefresh = true;
			bSharedCollectionDetailsNeedRefresh = true;
			ScheduleSharedCollectionRefresh();
		});

		// The shared staging may also be built by another session client, e.g. a Python script.
		//
		// This is broadcast after the build has invalidated dependent Instances' assembly output,
		// so that invalidation can't discard an assembly made here.
		PreviewCollection->OnCollectionBuilt.AddSPLambda(this, [this]()
		{
			bPreviewCollectionNeedsBuild = false;
			if (PreviewInstance.IsValid() && PreviewInstance->GetMetaHumanCollection() == PreviewCollection.Get())
			{
				PreviewInstance->Assemble(
					FMetaHumanCharacterAssembledNative::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnMetaHumanCharacterAssembled));
			}

			if (PartsViewWidget.IsValid())
			{
				PartsViewWidget->InvalidateSelectableState();
				PartsViewWidget->OnPreviewBuildComplete(true);
			}
		});
	}

	// Refresh the UI when the target Collection is rebuilt.
	//
	// Note that this could happen outside of this editor, e.g. if this is an Instance
	// editor and the Collection it references is rebuilt by the Collection editor.
	if (UMetaHumanCollection* const CollectionToWatch = GetCharacterEditor() ? GetCharacterEditor()->GetMetaHumanCollection() : nullptr)
	{
		CollectionToWatch->OnCollectionBuilt.AddSPLambda(this, [this]()
		{
			if (!CollectionEditingSession.IsValid() || !CollectionEditingSession->IsBusy())
			{
				ScheduleSharedCollectionRefresh();
			}
		});
	}

	// We need the viewport client to start out focused, or else it won't get ticked until
	// we click inside it. This makes sure streaming of assets will actually finish before
	// the user clicks on the viewport
	if (ViewportClient->Viewport)
	{
		ViewportClient->ReceivedFocus(ViewportClient->Viewport);
	}

	// TODO: hard-coded values to set the camera in a sensible initial location.
	// This should really be handled by a focus viewport to selection
	ViewportClient->SetViewLocation(FVector{ 0, 155, 115 });
	ViewportClient->SetViewRotation(FRotator{ 0, -90, 0 });
	ViewportClient->SetLookAtLocation(FVector{ 0, 0, 115 });
	ViewportClient->ViewFOV = 18.001738f; // Same FoV used in MHC

	// Enable the orbit camera by default
	ViewportClient->ToggleOrbitCamera(true);
}

#if WITH_DEV_AUTOMATION_TESTS
TSharedPtr<IPropertyHandle> FMetaHumanCharacterPaletteEditorToolkit::FindDetailsPropertyHandleForTesting(EDetailsPanelForTesting Panel, FName PropertyName, const UStruct* OwnerStruct) const
{
	const TSharedPtr<IDetailsView>& View = Panel == EDetailsPanelForTesting::Asset ? DetailsView : ItemDetailsView;
	if (!View.IsValid())
	{
		return nullptr;
	}
	TArray<TSharedRef<IDetailTreeNode>> Nodes = View->GetRootTreeNodes();
	for (int32 Index = 0; Index < Nodes.Num(); ++Index)
	{
		TSharedPtr<IPropertyHandle> Property = Nodes[Index]->CreatePropertyHandle();
		if (Property.IsValid() && Property->GetProperty()
			&& Property->GetProperty()->GetFName() == PropertyName
			&& (!OwnerStruct || Property->GetProperty()->GetOwnerStruct() == OwnerStruct))
		{
			return Property;
		}
		TArray<TSharedRef<IDetailTreeNode>> Children;
		Nodes[Index]->GetChildren(Children, true);
		Nodes.Append(Children);
	}
	return nullptr;
}

FMetaHumanPaletteItemKey FMetaHumanCharacterPaletteEditorToolkit::GetSelectedItemKeyForTesting() const
{
	return CurrentlySelectedItemKey;
}

void FMetaHumanCharacterPaletteEditorToolkit::RefreshSharedCollectionPresentationForTesting()
{
	RefreshSharedCollectionPresentation();
}

void FMetaHumanCharacterPaletteEditorToolkit::CompleteDeferredSelectionsForTesting()
{
	PartsViewWidget->OnPreviewBuildComplete(true);
}

bool FMetaHumanCharacterPaletteEditorToolkit::ActivateItemForTesting(const FMetaHumanPaletteItemKey& ItemKey)
{
	FMetaHumanCharacterPaletteItem Item;
	if (!PreviewInstance->GetMetaHumanCollection()->TryFindItem(ItemKey, Item))
	{
		return false;
	}
	OnPartsViewDoubleClick(MakeShared<FMetaHumanCharacterPaletteItem>(Item), Item.SlotName);
	return true;
}

AActor* FMetaHumanCharacterPaletteEditorToolkit::GetPreviewActorForTesting() const
{
	return PreviewActor.Get();
}

FText FMetaHumanCharacterPaletteEditorToolkit::GetViewportOverlayTextForTesting() const
{
	return StaticCastSharedPtr<FMetaHumanCharacterPaletteViewportClient>(ViewportClient)->OverlayText;
}

void FMetaHumanCharacterPaletteEditorToolkit::ClearSlotSelectionForTesting(FName SlotName)
{
	OnPartsViewDoubleClick(nullptr, SlotName);
}

void FMetaHumanCharacterPaletteEditorToolkit::EditInstanceParametersForTesting(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Parameters)
{
	InstanceParameterWrapper->UMetaHumanPaletteEditorCollectionInstanceParameters_Items.Reset();
	FMetaHumanPaletteEditorItemInstanceParameters& Item = InstanceParameterWrapper->UMetaHumanPaletteEditorCollectionInstanceParameters_Items.AddDefaulted_GetRef();
	Item.ItemPath = ItemPath;
	Item.InstanceParameters = Parameters;
	FProperty* ItemsProperty = FindFProperty<FProperty>(UMetaHumanPaletteEditorCollectionInstanceParameters::StaticClass(), GET_MEMBER_NAME_CHECKED(UMetaHumanPaletteEditorCollectionInstanceParameters, UMetaHumanPaletteEditorCollectionInstanceParameters_Items));
	FPropertyChangedEvent Event(ItemsProperty);
	TArray<TMap<FPropertyChangeEventContainerKey, int32>> IndicesPerObject;
	IndicesPerObject.Add({ { FPropertyChangeEventContainerKey(ItemsProperty), 0 } });
	Event.SetArrayIndexPerObject(IndicesPerObject);
	OnFinishedChangingInstanceParameters(Event);
}

UObject* FMetaHumanCharacterPaletteEditorToolkit::GetDetailsObjectForTesting() const
{
	return DetailsView.IsValid() && DetailsView->GetSelectedObjects().Num() == 1
		? DetailsView->GetSelectedObjects()[0].Get() : nullptr;
}
#endif

void FMetaHumanCharacterPaletteEditorToolkit::SetEditingObject(UObject* InObject)
{
	if (IsCollectionEditable() && PreviewCollection.IsValid())
	{
		FBaseAssetToolkit::SetEditingObject(PreviewCollection.Get());
	}
	else if (PreviewInstance.IsValid())
	{
		FBaseAssetToolkit::SetEditingObject(PreviewInstance.Get());
	}
	else
	{
		FBaseAssetToolkit::SetEditingObject(InObject);
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::ToggleAutoBuildForPreview()
{
	UMetaHumanCollection* Collection = GetCharacterEditor()->GetMetaHumanCollection();
	check(Collection);

	const FScopedTransaction Transaction(LOCTEXT("ToggleAutoBuildForPreviewTransaction", "Toggle Auto-Build Preview"));
	Collection->Modify();
	Collection->bAutoBuildForPreview = !Collection->bAutoBuildForPreview;
	Collection->MarkPackageDirty();
}

bool FMetaHumanCharacterPaletteEditorToolkit::IsAutoBuildForPreviewEnabled() const
{
	return GetCharacterEditor()->GetMetaHumanCollection()->bAutoBuildForPreview;
}

void FMetaHumanCharacterPaletteEditorToolkit::ApplyEditsToAsset()
{
	TGuardValue<bool> SessionNotificationGuard(bApplyingSharedSession, true);
	if (IsCollectionEditable())
	{
		if (!CollectionEditingSession.IsValid())
		{
			UE::MetaHuman::Private::ShowFailureNotification(LOCTEXT("NoCollectionEditingSession", "MetaHuman Collection editing session is unavailable; staged changes were not applied."));
			return;
		}
		if (CollectionEditingSession->HasUnappliedEdits())
		{
			const bool bHasUndoConflict = CollectionEditingSession->HasUndoConflict();
			if (bHasUndoConflict
				&& !UE::MetaHuman::Private::ConfirmApplyDespiteUndoConflict(CollectionEditingSession->HasRetiredStagingGraphConflict(), GetEditingAssetName()))
			{
				return;
			}
			const TValueOrError<void, FText> Result = CollectionSessionHandle->TryApplyChanges(/*bIncludeOtherClientsChanges=*/ true, bHasUndoConflict);
			if (Result.HasError())
			{
				UE::MetaHuman::Private::ShowFailureNotification(Result.GetError());
			}
		}
		return;
	}

	// Instance editor
	if (!InstanceEditingSession.IsValid())
	{
		UE::MetaHuman::Private::ShowFailureNotification(LOCTEXT("InstanceSessionApplyFailed", "MetaHuman Instance editing session is unavailable; changes were not applied."));
		return;
	}
	if (InstanceEditingSession->HasUnappliedEdits())
	{
		const bool bHasUndoConflict = InstanceEditingSession->HasUndoConflict();
		if (bHasUndoConflict
			&& !UE::MetaHuman::Private::ConfirmApplyDespiteUndoConflict(/*bRetiredStagingGraph=*/ false, GetEditingAssetName()))
		{
			return;
		}
		const TValueOrError<void, FText> Result = InstanceSessionHandle->TryApplyChanges(/*bIncludeOtherClientsChanges=*/ true, bHasUndoConflict);
		if (Result.HasError())
		{
			UE::MetaHuman::Private::ShowFailureNotification(Result.GetError());
		}
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::BuildForProduction()
{
	// Commits any staged edits and always runs a full Production build.
	//
	// Useful if the source assets have changed and you need to rebuild the Collection.
	if (!CollectionEditingSession.IsValid())
	{
		UE::MetaHuman::Private::ShowFailureNotification(LOCTEXT("NoCollectionEditingSession", "MetaHuman Collection editing session is unavailable; staged changes were not applied."));
		return;
	}
	const bool bHasUndoConflict = CollectionEditingSession->HasUndoConflict();
	if (bHasUndoConflict
		&& !UE::MetaHuman::Private::ConfirmApplyDespiteUndoConflict(CollectionEditingSession->HasRetiredStagingGraphConflict(), GetEditingAssetName()))
	{
		return;
	}
	TGuardValue<bool> SessionNotificationGuard(bApplyingSharedSession, true);
	const TValueOrError<void, FText> Result = CollectionSessionHandle->TryApplyChangesWithBuildInput(FInstancedStruct(), /*bIncludeOtherClientsChanges=*/ true, bHasUndoConflict);
	if (Result.HasError())
	{
		UE::MetaHuman::Private::ShowFailureNotification(Result.GetError());
	}
}

bool FMetaHumanCharacterPaletteEditorToolkit::IsApplyButtonEnabled() const
{
	return (CollectionEditingSession.IsValid() && CollectionEditingSession->HasUnappliedEdits())
		|| (InstanceEditingSession.IsValid() && InstanceEditingSession->HasUnappliedEdits());
}

void FMetaHumanCharacterPaletteEditorToolkit::SaveAsset_Execute()
{
	if (PromptToApplyEditsBeforeSave())
	{
		FBaseAssetToolkit::SaveAsset_Execute();
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::SaveAssetAs_Execute()
{
	if (PromptToApplyEditsBeforeSave())
	{
		FBaseAssetToolkit::SaveAssetAs_Execute();
	}
}

FString FMetaHumanCharacterPaletteEditorToolkit::GetEditingAssetName() const
{
	const UMetaHumanCharacterPaletteAssetEditor* Editor = GetCharacterEditor();
	if (!Editor)
	{
		return FString();
	}

	const UObject* EditingAsset = Editor->IsCollectionEditable()
		? static_cast<const UObject*>(Editor->GetMetaHumanCollection())
		: static_cast<const UObject*>(Editor->GetMetaHumanInstance());

	return EditingAsset ? EditingAsset->GetName() : FString();
}

bool FMetaHumanCharacterPaletteEditorToolkit::PromptToApplyEditsBeforeSave()
{
	if (!IsApplyButtonEnabled())
	{
		return true;
	}

	TSharedRef<SCustomDialog> Dialog = SNew(SCustomDialog)
		.Title(FText::Format(LOCTEXT("ApplyChangesOnSaveTitleFmt", "Apply Changes? -- {0}"), FText::FromString(GetEditingAssetName())))
		.Content()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ApplyChangesOnSaveMessage",
				"This asset has unapplied edits.\n\n"
				"Saving without applying will mean your edits aren't saved into the asset.\n\n"
				"Would you like to apply your changes before saving?"))
			.AutoWrapText(true)
		]
		.Buttons({
			SCustomDialog::FButton(LOCTEXT("ApplyAndSave", "Apply changes and save"))
				.SetPrimary(true)
				.SetButtonRole(SCustomDialog::EButtonRole::Confirm)
				.SetFocus(),
			SCustomDialog::FButton(LOCTEXT("SaveWithoutApplying", "Save without applying changes")),
			SCustomDialog::FButton(LOCTEXT("CancelSave", "Cancel"))
				.SetButtonRole(SCustomDialog::EButtonRole::Cancel)
		});

	// ShowModal returns the index of the button pressed, or -1 if the window was closed
	const int32 Pressed = Dialog->ShowModal();
	if (Pressed == 0)
	{
		ApplyEditsToAsset();
		return !IsApplyButtonEnabled();
	}
	if (Pressed == 1)
	{
		return true;
	}

	// Pressed == 2 (Cancel) or -1 (window dismissed) -- abort the save.
	return false;
}

bool FMetaHumanCharacterPaletteEditorToolkit::OnRequestClose(EAssetEditorCloseReason InCloseReason)
{
	if (InCloseReason == EAssetEditorCloseReason::EditorRefreshRequested)
	{
		// Refresh reopens the same asset; other clients may still need its staged edits.
		return FBaseAssetToolkit::OnRequestClose(InCloseReason);
	}

	// Skip the prompt for non-interactive close paths.
	if (InCloseReason == EAssetEditorCloseReason::AssetForceDeleted
		|| InCloseReason == EAssetEditorCloseReason::AssetUnloadingOrInvalid)
	{
		const bool bShouldClose = FBaseAssetToolkit::OnRequestClose(InCloseReason);
		if (bShouldClose)
		{
			UMetaHumanCollectionEditingSubsystem* EditingSubsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
			if (CollectionEditingSession.IsValid())
			{
				EditingSubsystem->ReleaseCollectionSession(GetCharacterEditor()->GetMetaHumanCollection(), true);
			}
			if (InstanceEditingSession.IsValid())
			{
				EditingSubsystem->ReleaseInstanceSession(GetCharacterEditor()->GetMetaHumanInstance(), true);
			}
		}
		return bShouldClose;
	}

	bool bDiscardOnClose = false;
	if (IsApplyButtonEnabled())
	{
		// While an agent is working here, closing leaves the edits staged for it to continue, rather than discarding them.
		const UMetaHumanEditingSessionBase* Session = GetEditingSession();
		const TArray<FString> ActiveClients = Session ? Session->GetActiveScriptClientsWithChanges() : TArray<FString>();
		const TArray<FString> DepartedClients = Session ? Session->GetDepartedScriptClientsWithChanges() : TArray<FString>();
		const bool bAgentIsWorking = !ActiveClients.IsEmpty();

		FText Message;
		if (bAgentIsWorking)
		{
			Message = FText::Format(LOCTEXT("ApplyChangesOnCloseWithAgentMessageFmt",
				"This asset has unapplied edits, and {0} is still working on it.\n\n"
				"Would you like to apply the edits before closing, or leave them staged for {0} to continue?"),
				FText::FromString(FString::Join(ActiveClients, TEXT(", "))));
		}
		else if (!DepartedClients.IsEmpty())
		{
			Message = FText::Format(LOCTEXT("ApplyChangesOnCloseWithAgentEditsMessageFmt",
				"This asset has unapplied edits, including edits by {0}.\n\n"
				"Closing the editor without applying will discard those edits.\n\n"
				"Would you like to apply the changes before closing?"),
				FText::FromString(FString::Join(DepartedClients, TEXT(", "))));
		}
		else
		{
			Message = LOCTEXT("ApplyChangesOnCloseMessage",
				"This asset has unapplied edits.\n\n"
				"Closing the editor without applying will discard those edits.\n\n"
				"Would you like to apply your changes before closing?");
		}

		const SCustomDialog::FButton SecondButton = bAgentIsWorking
			? SCustomDialog::FButton(FText::Format(LOCTEXT("LeaveOpenForAgentOnClose", "Leave open for {0}"), FText::FromString(FString::Join(ActiveClients, TEXT(", ")))))
			: SCustomDialog::FButton(LOCTEXT("DiscardChangesOnClose", "Discard changes"));

		TSharedRef<SCustomDialog> Dialog = SNew(SCustomDialog)
			.Title(FText::Format(LOCTEXT("ApplyChangesOnCloseTitleFmt", "Apply Changes? -- {0}"), FText::FromString(GetEditingAssetName())))
			.Content()
			[
				SNew(STextBlock)
				.Text(Message)
				.AutoWrapText(true)
			]
			.Buttons({
				SCustomDialog::FButton(LOCTEXT("ApplyChangesOnClose", "Apply changes"))
					.SetPrimary(true)
					.SetButtonRole(SCustomDialog::EButtonRole::Confirm)
					.SetFocus(),
				SecondButton,
				SCustomDialog::FButton(LOCTEXT("CancelClose", "Cancel"))
					.SetButtonRole(SCustomDialog::EButtonRole::Cancel)
			});

		// ShowModal returns the index of the button pressed, or -1 if the window was closed
		const int32 Pressed = Dialog->ShowModal();
		if (Pressed == 0)
		{
			ApplyEditsToAsset();
			if (IsApplyButtonEnabled())
			{
				return false;
			}
		}
		else if (Pressed == 2 || Pressed == -1)
		{
			// User cancelled or dismissed the dialog -- abort the close.
			return false;
		}
		else
		{
			// Pressed == 1: Discard, or leave the edits staged for the agent that's working on them.
			bDiscardOnClose = !bAgentIsWorking;
		}
	}

	const bool bShouldClose = FBaseAssetToolkit::OnRequestClose(InCloseReason);
	if (bShouldClose && bDiscardOnClose)
	{
		if (CollectionEditingSession.IsValid())
		{
			CollectionSessionHandle->TryDiscardChanges(/*bIncludeOtherClientsChanges=*/ true);
		}
		if (InstanceEditingSession.IsValid())
		{
			InstanceSessionHandle->TryDiscardChanges(/*bIncludeOtherClientsChanges=*/ true);
		}
	}
	return bShouldClose;
}

void FMetaHumanCharacterPaletteEditorToolkit::ToggleAutoApplyInstanceEdits()
{
	bShouldAutoApplyInstanceEdits = !bShouldAutoApplyInstanceEdits;
}

bool FMetaHumanCharacterPaletteEditorToolkit::ShouldAutoApplyInstanceEdits() const
{
	return bShouldAutoApplyInstanceEdits;
}

void FMetaHumanCharacterPaletteEditorToolkit::ToggleBuildAllItemsOnEdit()
{
	const UMetaHumanCharacterPaletteAssetEditor* Editor = GetCharacterEditor();
	UMetaHumanCollection* Collection = Editor->GetMetaHumanCollection();
	check(Collection);

	const FScopedTransaction Transaction(LOCTEXT("ToggleBuildAllItemsOnEditTransaction", "Toggle Build All Items On Edit"));
	Collection->Modify();
	Collection->bBuildAllItemsForPreview = !Collection->bBuildAllItemsForPreview;
	Collection->MarkPackageDirty();

	// Force a build on the next edit to make sure the new policy is used
	bPreviewCollectionNeedsBuild = true;
}

bool FMetaHumanCharacterPaletteEditorToolkit::ShouldBuildAllItemsOnEdit() const
{
	const UMetaHumanCharacterPaletteAssetEditor* Editor = GetCharacterEditor();
	check(Editor->GetMetaHumanCollection());
	
	return Editor->GetMetaHumanCollection()->bBuildAllItemsForPreview;
}

void FMetaHumanCharacterPaletteEditorToolkit::ClearBuildCache()
{
	check(PreviewCollection.IsValid());

	TSharedRef<SCustomDialog> Dialog = SNew(SCustomDialog)
		.Title(LOCTEXT("ClearBuildCacheTitle", "Clear Build Cache"))
		.Content()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ClearBuildCacheMessage",
				"This will clear the build cache for this Collection.\n\n"
				"The next time the Collection is built, all items will be rebuilt from scratch, which may take a long time.\n\n"
				"Do you want to continue?"))
			.AutoWrapText(true)
		]
		.Buttons({
			SCustomDialog::FButton(LOCTEXT("ClearBuildCacheConfirm", "Clear Build Cache"))
				.SetPrimary(true),
			SCustomDialog::FButton(LOCTEXT("ClearBuildCacheCancel", "Cancel"))
		});

	// ShowModal returns the index of the button pressed, or -1 if the window was closed
	if (Dialog->ShowModal() == 0)
	{
		PreviewCollection->RefreshBuildCacheGuid();
		if (CollectionEditingSession.IsValid())
		{
			CollectionSessionHandle->NotifyStagedCollectionModified();
		}
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::UpdatePreview()
{
	TSharedRef<FMetaHumanCharacterPaletteViewportClient> PaletteViewportClient = StaticCastSharedPtr<FMetaHumanCharacterPaletteViewportClient>(ViewportClient).ToSharedRef();
	PaletteViewportClient->OverlayText = FText::GetEmpty();

	const bool bShowProductionBuild = ShouldViewportShowProductionBuild();
	UMetaHumanCollection* Collection;
	if (!bShowProductionBuild)
	{
		check(PreviewCollection.IsValid());
		Collection = PreviewCollection.Get();
	}
	else
	{
		const UMetaHumanCharacterPaletteAssetEditor* Editor = GetCharacterEditor();
		check(Editor->GetMetaHumanCollection());
		Collection = Editor->GetMetaHumanCollection();
	}

	FText MissingBuildMessage;
	if (IsCollectionEditable())
	{
		MissingBuildMessage = CollectionEditingSession->HasUnappliedEdits()
			? LOCTEXT("ApplyEditsToPopulateViewport", "Apply edits to populate viewport")
			: LOCTEXT("RebuildToPopulateViewport", "Click the Rebuild toolbar button to populate viewport");
	}
	else
	{
		MissingBuildMessage = LOCTEXT("RebuildReferencedCollectionToPopulateViewport", "Rebuild the referenced Collection to populate viewport");
	}

	if (!Collection->GetEditorPipeline())
	{
		ShowPreviewFailure(MissingBuildMessage);
		return;
	}

	if (PreviewInstance->GetMetaHumanCollection() != Collection)
	{
		DestroyPreviewActor();

		PreviewInstance->SetMetaHumanCollection(Collection);
	}

	const bool bCollectionNeedsBuild = !bShowProductionBuild && bPreviewCollectionNeedsBuild;

	if (!bCollectionNeedsBuild)
	{
		if (!Collection->IsBuilt())
		{
			ShowPreviewFailure(MissingBuildMessage);
			return;
		}

		PreviewInstance->Assemble(
			FMetaHumanCharacterAssembledNative::CreateSP(this, &FMetaHumanCharacterPaletteEditorToolkit::OnMetaHumanCharacterAssembled));
		return;
	}

	if (!IsAutoBuildForPreviewEnabled())
	{
		if (!Collection->IsBuilt() || !PreviewActor.IsValid())
		{
			ShowPreviewFailure(MissingBuildMessage);
		}
		return;
	}

	// We should never be building a Production collection to show a preview
	check(Collection->GetQuality() != EMetaHumanCharacterPaletteBuildQuality::Production);

	TArray<FMetaHumanPinnedSlotSelection> PinnedSlotSelections;
	if (!ShouldBuildAllItemsOnEdit())
	{
		PinnedSlotSelections = PreviewInstance->ToPinnedSlotSelections(EMetaHumanUnusedSlotBehavior::PinnedToEmpty);
	}

	FScopedSlowTask SlowTask(0, LOCTEXT("BuildPreviewCollectionSlowTask", "Building Collection for Preview..."));
	SlowTask.MakeDialog();

	Collection->Build(
		FInstancedStruct(),
		UMetaHumanCollection::FOnBuildComplete::CreateLambda(
			[Toolkit = SharedThis(this), MissingBuildMessage](EMetaHumanBuildStatus Status)
			{
				// Success is handled by the staged Collection's OnCollectionBuilt subscription.
				if (Status != EMetaHumanBuildStatus::Succeeded)
				{
					Toolkit->ShowPreviewFailure(MissingBuildMessage);

					if (Toolkit->PartsViewWidget.IsValid())
					{
						Toolkit->PartsViewWidget->OnPreviewBuildComplete(false);
					}

					UE::MetaHuman::Private::ShowFailureNotification(LOCTEXT(
						"BuildPreviewCollectionFailed",
						"Failed to build MetaHuman Collection for preview. See the log for details."));
				}
			}),
		PinnedSlotSelections);
}

void FMetaHumanCharacterPaletteEditorToolkit::ShowPreviewFailure(const FText& Message)
{
	DestroyPreviewActor();
	ClearInstanceParameterDetails();
	StaticCastSharedPtr<FMetaHumanCharacterPaletteViewportClient>(ViewportClient)->OverlayText = Message;
}

void FMetaHumanCharacterPaletteEditorToolkit::DestroyPreviewActor()
{
	if (!PreviewActor.IsValid())
	{
		return;
	}

	// The preview actor is derived display state that this toolkit tracks itself. Preview updates can run
	// while a transaction is open (the color picker keeps one open for its whole lifetime), and if that
	// transaction recorded the destroy, undoing it would resurrect an actor the toolkit no longer tracks.
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);
	PreviewActor->Destroy();
	PreviewActor = nullptr;
}

void FMetaHumanCharacterPaletteEditorToolkit::RefreshInstanceParameterDisplayNames()
{
	const UMetaHumanCollection* AuthoringCollection = PreviewCollection.IsValid()
		? PreviewCollection.Get()
		: PreviewInstance->GetMetaHumanCollection();
	if (!AuthoringCollection)
	{
		return;
	}
	for (FMetaHumanPaletteEditorItemInstanceParameters& Parameters : InstanceParameterWrapper->UMetaHumanPaletteEditorCollectionInstanceParameters_Items)
	{
		const UMetaHumanCharacterPalette* ContainingPalette = nullptr;
		FMetaHumanCharacterPaletteItem Item;
		const bool bIsSelected = PreviewInstance->GetSlotSelections().ContainsByPredicate([&Parameters](const FMetaHumanPipelineSlotSelection& Selection)
		{
			return Selection.GetSelectedItemPath() == Parameters.ItemPath;
		});
		if (!bIsSelected || !AuthoringCollection->TryResolveItem(Parameters.ItemPath, ContainingPalette, Item))
		{
			ClearInstanceParameterDetails();
			return;
		}
		Parameters.DisplayName = Item.GetOrGenerateDisplayName();
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::ClearInstanceParameterDetails()
{
	InstanceParameterWrapper->UMetaHumanPaletteEditorCollectionInstanceParameters_Items.Reset();
	if (ItemInstanceParametersDetailsView)
	{
		ItemInstanceParametersDetailsView->SetObject(nullptr);
	}
}

void FMetaHumanCharacterPaletteEditorToolkit::OnMetaHumanCharacterAssembled(EMetaHumanCharacterAssemblyResult Status)
{
	check(PreviewInstance.IsValid());

	if (Status != EMetaHumanCharacterAssemblyResult::Succeeded)
	{
		const FText FailureMessage = LOCTEXT("AssembleInstanceFailed", "Failed to assemble MetaHuman Instance. See the log for details.");
		ShowPreviewFailure(FailureMessage);
		UE::MetaHuman::Private::ShowFailureNotification(FailureMessage);
		return;
	}

	DestroyPreviewActor();

	UMetaHumanCollection* Collection = PreviewInstance->GetMetaHumanCollection();
	if (!Collection
		|| !Collection->GetPipeline()
		|| !Collection->GetPipeline()->GetActorClass()
		|| !Collection->GetPipeline()->GetActorClass()->ImplementsInterface(UMetaHumanCharacterActorInterface::StaticClass()))
	{
		ShowPreviewFailure(LOCTEXT("NoCompatibleViewportActor", "The Collection Pipeline does not provide a compatible viewport actor."));
		return;
	}

	// Populate instance parameter details view
	{
		const UMetaHumanCollection* AuthoringCollection = PreviewCollection.IsValid() ? PreviewCollection.Get() : Collection;
		TArray<FMetaHumanPaletteEditorItemInstanceParameters> UpdatedParameters;
		for (const FMetaHumanPipelineSlotSelectionData& SlotSelectionData : PreviewInstance->GetSlotSelectionData())
		{
			const FMetaHumanPaletteItemPath ItemPath = SlotSelectionData.Selection.GetSelectedItemPath();
			FInstancedPropertyBag ItemInstanceParameters = PreviewInstance->GetCurrentInstanceParametersForItem(ItemPath);

			if (ItemInstanceParameters.IsValid())
			{
				FMetaHumanPaletteEditorItemInstanceParameters& ItemParameters = 
					UpdatedParameters.AddDefaulted_GetRef();

				ItemParameters.ItemPath = ItemPath;
				ItemParameters.InstanceParameters = MoveTemp(ItemInstanceParameters);

				// Resolve a friendly display name for the details panel category header.
				const UMetaHumanCharacterPalette* ContainingPalette = nullptr;
				FMetaHumanCharacterPaletteItem ResolvedItem;
				if (AuthoringCollection->TryResolveItem(ItemPath, ContainingPalette, ResolvedItem))
				{
					ItemParameters.DisplayName = ResolvedItem.GetOrGenerateDisplayName();
				}
			}
		}
		
		TArray<FMetaHumanPaletteEditorItemInstanceParameters>& DisplayedParameters = InstanceParameterWrapper->UMetaHumanPaletteEditorCollectionInstanceParameters_Items;
		bool bCanReuseRows = DisplayedParameters.Num() == UpdatedParameters.Num();
		for (int32 Index = 0; bCanReuseRows && Index < UpdatedParameters.Num(); ++Index)
		{
			bCanReuseRows = DisplayedParameters[Index].ItemPath == UpdatedParameters[Index].ItemPath
				&& DisplayedParameters[Index].InstanceParameters.GetPropertyBagStruct() == UpdatedParameters[Index].InstanceParameters.GetPropertyBagStruct();
		}
		if (bCanReuseRows)
		{
			// Keep property storage and customizations alive while modeless editors preview changes.
			for (int32 Index = 0; Index < UpdatedParameters.Num(); ++Index)
			{
				DisplayedParameters[Index].DisplayName = UpdatedParameters[Index].DisplayName;
				DisplayedParameters[Index].InstanceParameters.CopyMatchingValuesByName(UpdatedParameters[Index].InstanceParameters);
			}
		}
		else
		{
			DisplayedParameters = MoveTemp(UpdatedParameters);
			if (ItemInstanceParametersDetailsView)
			{
				const bool bForceRefresh = true;
				ItemInstanceParametersDetailsView->SetObject(InstanceParameterWrapper.Get(), bForceRefresh);
			}
		}
	}

	// See DestroyPreviewActor: spawning must not be recorded by a transaction that happens to be open.
	TGuardValue<ITransaction*> SuppressTransaction(GUndo, nullptr);
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParameters.ObjectFlags &= ~RF_Transactional;
	PreviewActor = TWeakObjectPtr(PreviewScene->GetWorld()->SpawnActor<AActor>(Collection->GetPipeline()->GetActorClass(), SpawnParameters));
	if (!PreviewActor.IsValid())
	{
		ShowPreviewFailure(LOCTEXT("ViewportActorSpawnFailed", "Failed to create the viewport actor. See the log for details."));
		return;
	}
	StaticCastSharedPtr<FMetaHumanCharacterPaletteViewportClient>(ViewportClient)->OverlayText = FText::GetEmpty();

	check(PreviewActor->Implements<UMetaHumanCharacterActorInterface>());

	IMetaHumanCharacterActorInterface::Execute_SetMetaHumanInstance(PreviewActor.Get(), PreviewInstance.Get());
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	// Old name for SetMetaHumanInstance
	IMetaHumanCharacterActorInterface::Execute_SetCharacterInstance(PreviewActor.Get(), PreviewInstance.Get());
PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

UMetaHumanCharacterPaletteAssetEditor* FMetaHumanCharacterPaletteEditorToolkit::GetMutableCharacterEditor()
{
	return Cast<UMetaHumanCharacterPaletteAssetEditor>(OwningAssetEditor);
}

const UMetaHumanCharacterPaletteAssetEditor* FMetaHumanCharacterPaletteEditorToolkit::GetCharacterEditor() const
{
	return Cast<UMetaHumanCharacterPaletteAssetEditor>(OwningAssetEditor);
}

bool FMetaHumanCharacterPaletteEditorToolkit::IsCollectionEditable() const
{
	return GetCharacterEditor() && GetCharacterEditor()->IsCollectionEditable();
}

bool FMetaHumanCharacterPaletteEditorToolkit::ShouldViewportShowProductionBuild() const
{
	// Cosmetic edits remain pending, but do not make the committed built data unsuitable for assembly.
	return !(CollectionEditingSession.IsValid() && CollectionEditingSession->HasCollectionBuildEdits());
}

#undef LOCTEXT_NAMESPACE
