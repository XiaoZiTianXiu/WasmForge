// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanParameterMappingTable.h"
#include "MetaHumanCharacterPipeline.h"
#include "MetaHumanPaletteItemPath.h"

#include "PreviewScene.h"
#include "Tools/BaseAssetToolkit.h"

#include "MetaHumanCharacterPaletteEditorToolkit.generated.h"

class AActor;
enum class EMetaHumanCharacterAssemblyResult : uint8;
struct FMetaHumanCharacterPaletteItem;
class FPreviewScene;
class IDetailsView;
class IPropertyHandle;
class UMetaHumanCharacterPaletteAssetEditor;
class UMetaHumanCharacterPaletteItemWrapper;
class UMetaHumanCollection;
class UMetaHumanCollectionPipeline;
class UMetaHumanCollectionEditingSession;
class UMetaHumanCollectionSessionHandle;
class UMetaHumanEditingSessionBase;
class UMetaHumanInstanceEditingSession;
class UMetaHumanInstanceSessionHandle;
class SCollectionItemTileView;

USTRUCT()
struct FMetaHumanPaletteEditorItemInstanceParameters
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FMetaHumanPaletteItemPath ItemPath;

	/** Friendly name for the item, used as the category header by the details customization. */
	UPROPERTY()
	FText DisplayName;

	UPROPERTY(EditAnywhere, Category = "Overrides", meta = (FixedLayout, ShowOnlyInnerProperties))
	FInstancedPropertyBag InstanceParameters;
};

UCLASS(Transient)
class UMetaHumanPaletteEditorCollectionInstanceParameters : public UObject
{
	GENERATED_BODY()

public:
	// This name needs to be unique among any properties defined in Instance Parameter structs provided by item pipelines,
	// because of the way property change notifications work.
	UPROPERTY(EditAnywhere, Category = "Costume", meta = (ShowOnlyInnerProperties))
	TArray<FMetaHumanPaletteEditorItemInstanceParameters> UMetaHumanPaletteEditorCollectionInstanceParameters_Items;
};

/**
 * The core class of the Palette editor
 */
class FMetaHumanCharacterPaletteEditorToolkit : public FBaseAssetToolkit
{
public:
	FMetaHumanCharacterPaletteEditorToolkit(UMetaHumanCharacterPaletteAssetEditor* InOwningAssetEditor);
	virtual ~FMetaHumanCharacterPaletteEditorToolkit() override;

#if WITH_DEV_AUTOMATION_TESTS
	enum class EDetailsPanelForTesting : uint8
	{
		Asset,
		Item
	};

	/** Returns the panel's handle for the named property, so tests can read and edit it as a user would. */
	TSharedPtr<IPropertyHandle> FindDetailsPropertyHandleForTesting(EDetailsPanelForTesting Panel, FName PropertyName, const UStruct* OwnerStruct = nullptr) const;
	UObject* GetDetailsObjectForTesting() const;
	SCollectionItemTileView* GetItemsViewForTesting() const
	{
		return PartsViewWidget.Get();
	}
	bool DoesPreviewNeedBuildForTesting() const
	{
		return bPreviewCollectionNeedsBuild;
	}
	AActor* GetPreviewActorForTesting() const;
	FText GetViewportOverlayTextForTesting() const;
	FMetaHumanPaletteItemKey GetSelectedItemKeyForTesting() const;
	void RefreshSharedCollectionPresentationForTesting();
	bool ActivateItemForTesting(const FMetaHumanPaletteItemKey& ItemKey);
	void ClearSlotSelectionForTesting(FName SlotName);
	void CompleteDeferredSelectionsForTesting();
	void EditInstanceParametersForTesting(const FMetaHumanPaletteItemPath& ItemPath, const FInstancedPropertyBag& Parameters);
#endif

protected:
	// Begin FBaseAssetToolkit interface
	virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	virtual AssetEditorViewportFactoryFunction GetViewportDelegate() override;
	virtual TSharedPtr<FEditorViewportClient> CreateEditorViewportClient() const override;
	virtual TSharedRef<IDetailsView> CreateDetailsView() override;
	virtual void RegisterToolbar() override;
	virtual void PostInitAssetEditor() override;
	virtual void SetEditingObject(UObject* InObject) override;
	virtual void SaveAsset_Execute() override;
	virtual void SaveAssetAs_Execute() override;
	virtual bool OnRequestClose(EAssetEditorCloseReason InCloseReason) override;
	// End FBaseAssetToolkit interface

private:
	TSharedRef<SDockTab> SpawnTab_PartsView(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnTab_ItemDetails(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnTab_ItemInstanceParameters(const FSpawnTabArgs& Args);
	void OnPartsViewSelectionChanged(TSharedPtr<FMetaHumanCharacterPaletteItem> NewSelectedItem, ESelectInfo::Type SelectInfo);
	void OnPartsViewDoubleClick(TSharedPtr<FMetaHumanCharacterPaletteItem> Item, FName SlotName);
	void OnFinishedChangingItemProperties(const FPropertyChangedEvent& Event);
	void OnFinishedChangingInstanceParameters(const FPropertyChangedEvent& Event);
	void OnCollectionModified();
	void OnDeferredInstanceSelectionModified();
	/** Records an edit already made to PreviewInstance in whichever session owns it. */
	void MarkSessionInstanceEdited();
	void OnSharedCollectionSessionChanged();
	void OnSharedCollectionBuildInvalidated();
	void OnSharedCollectionInstanceChanged();
	void OnSharedCollectionItemKeyChanged(const FMetaHumanPaletteItemKey& OldKey, const FMetaHumanPaletteItemKey& NewKey);
	void OnSharedCollectionChangesApplied(bool bStagedCollectionReplaced);
	void OnSharedCollectionDirectSettingsChanged();
	void OnSharedInstanceSessionChanged();
	void OnSharedInstanceChangesApplied();
	void RefreshSharedCollectionPresentation();
	void ScheduleSharedCollectionRefresh();
	void OnFinishedChangingCollectionProperties(const FPropertyChangedEvent& Event);
	
	void ToggleAutoBuildForPreview();
	bool IsAutoBuildForPreviewEnabled() const;

	void ApplyEditsToAsset();
	void BuildForProduction();
	bool IsApplyButtonEnabled() const;

	// Shows a dialog when there are unapplied edits, asking if the user wants to apply before 
	// saving.
	//
	// Returns true if the save should continue.
	bool PromptToApplyEditsBeforeSave();

	// Returns the short name of the asset being edited
	FString GetEditingAssetName() const;

	void ToggleAutoApplyInstanceEdits();
	bool ShouldAutoApplyInstanceEdits() const;

	void ToggleBuildAllItemsOnEdit();
	bool ShouldBuildAllItemsOnEdit() const;

	void ClearBuildCache();

	UMetaHumanEditingSessionBase* GetEditingSession() const;

	/** Describes script clients working on, or with changes waiting in, the session. Empty if there are none. */
	FText GetScriptClientsBannerText() const;
	bool HasActiveScriptClientsWithChanges() const;
	void DismissScriptClients();

	void UpdatePreview();
	void ShowPreviewFailure(const FText& Message);
	void DestroyPreviewActor();
	void OnMetaHumanCharacterAssembled(EMetaHumanCharacterAssemblyResult Status);
	void ClearInstanceParameterDetails();
	void RefreshInstanceParameterDisplayNames();

	UMetaHumanCharacterPaletteAssetEditor* GetMutableCharacterEditor();
	const UMetaHumanCharacterPaletteAssetEditor* GetCharacterEditor() const;

	bool IsCollectionEditable() const;
	bool ShouldViewportShowProductionBuild() const;

	// The preview scene displayed in the viewport of the asset editor.
	TUniquePtr<FPreviewScene> PreviewScene;

	// The actor spawned in the world of the preview scene
	//
	// This is a weak pointer because the PreviewScene should hold a strong reference to the actor,
	// so the actor won't be deleted while the scene is alive, but we don't want this to become a
	// dangling pointer after the scene is cleaned up.
	TWeakObjectPtr<AActor> PreviewActor;

	TArray<TSharedPtr<FMetaHumanCharacterPaletteItem>> ListItems;

	TSharedPtr<IDetailsView> ItemDetailsView;
	TSharedPtr<IDetailsView> ItemInstanceParametersDetailsView;
	TSharedPtr<SCollectionItemTileView> PartsViewWidget;
	TSharedPtr<FMetaHumanCharacterPaletteItem> CurrentlySelectedItem;
	FMetaHumanPaletteItemKey CurrentlySelectedItemKey;

	TStrongObjectPtr<UMetaHumanCharacterPaletteItemWrapper> ItemWrapper;
	TStrongObjectPtr<UMetaHumanPaletteEditorCollectionInstanceParameters> InstanceParameterWrapper;

	// Interactive handles keep the sessions alive during normal editor use.
	TStrongObjectPtr<UMetaHumanCollectionSessionHandle> CollectionSessionHandle;
	TStrongObjectPtr<UMetaHumanInstanceSessionHandle> InstanceSessionHandle;
	TStrongObjectPtr<UMetaHumanCollectionEditingSession> CollectionEditingSession;
	TStrongObjectPtr<UMetaHumanInstanceEditingSession> InstanceEditingSession;
	TStrongObjectPtr<UMetaHumanCollection> PreviewCollection;
	TStrongObjectPtr<UMetaHumanInstance> PreviewInstance;

	bool bSharedCollectionRefreshScheduled = false;
	bool bSharedCollectionItemsNeedRefresh = false;
	bool bSharedCollectionRefreshPreserveSelection = false;
	bool bSharedCollectionDetailsNeedRefresh = false;
	bool bSharedPreviewNeedsRefresh = false;
	bool bApplyingSharedSession = false;
	TWeakObjectPtr<UMetaHumanCollectionPipeline> LastPresentedPipeline;
	bool bPreviewCollectionNeedsBuild = false;
	bool bShouldAutoApplyInstanceEdits = true;
};
