// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAnimNextEditorModule.h"
#include "Module/ModuleEventPropertyCustomization.h"
#include "UAFUserDefinedTypeListeners.h"
#include "UObject/TopLevelAssetPath.h"
#include "Variables/UAFAssetDataPropertyCustomization.h"
#include "Variables/UAFNativeSharedVariablesStructCustomization.h"
#include "PIEAssetCompilationHandler.h"

class UAnimNextWorkspaceSchema;
class FAnimNextGraphPanelNodeFactory;
class UAnimNextWorkspaceEditorMode;
class FAnimNextGraphPanelPinFactoryEditor;
class UAnimNextVariableEntry;
class UUserDefinedStruct;

namespace UE::UAF::Editor
{
	class FParamNamePropertyTypeIdentifier;
	class FLocatorContext;
}

namespace UE::Workspace
{
	class IWorkspaceEditorModule;
}

namespace UE::UAF::Editor
{

class FAnimNextEditorModule : public IAnimNextEditorModule
{
	friend UAnimNextWorkspaceSchema;
	friend UAnimNextWorkspaceEditorMode;

private:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	// IAnimNextEditorModule interface
	virtual void RegisterLocatorFragmentEditorType(FName InLocatorFragmentEditorName) override;
	virtual void UnregisterLocatorFragmentEditorType(FName InLocatorFragmentEditorName) override;
	virtual void AddWorkspaceSupportedAssetClass(const FTopLevelAssetPath& InClassAssetPath) override;
	virtual void RemoveWorkspaceSupportedAssetClass(const FTopLevelAssetPath& InClassAssetPath) override;
	virtual FDelegateHandle RegisterGraphMenuActionsProvider(const FOnCollectGraphMenuActionsDelegate& InCollectDelegate) override;
	virtual void UnregisterGraphMenuActionsProvider(const FDelegateHandle& InDelegateHandle) override;
	virtual void RegisterAssetCompilationHandler(const FTopLevelAssetPath& InClassPath, FAssetCompilationHandlerFactoryDelegate InAssetCompilationHandlerFactory) override;
	virtual void UnregisterAssetCompilationHandler(const FTopLevelAssetPath& InClassPath) override;
	virtual FDelegateHandle RegisterNodeDblClickHandler(const FNodeDblClickNotificationDelegate& InNodeDblClickNotificationDelegate) override;
	virtual void UnregisterNodeDblClickHandler(const FDelegateHandle& InDelegateHandle) override;
	virtual void EnableAssetWizard() override;
	virtual void DisableAssetWizard() override;

private:
	void CollectGraphMenuActions(const TWeakPtr<UE::Workspace::IWorkspaceEditor>& WorkspaceEditor, FGraphContextMenuBuilder& InContextMenuBuilder, const FActionMenuContextData& InActionMenuContextData);

	void RegisterWorkspaceDocumentTypes(Workspace::IWorkspaceEditorModule& WorkspaceEditorModule);
	void UnregisterWorkspaceDocumentTypes();

	const FAssetCompilationHandlerFactoryDelegate* FindAssetCompilationHandlerFactory(UClass* InAssetClass) const;

	/** Nulls out any user-defined-struct referenced in variable entry types */
	void HandleInMemoryAssetDeleted(UObject* InDeletedObject);

	/** Snapshots variables on UDS pending deletion so a Replace-References swap can be reconciled in PostDelete. */
	void HandleAssetsPreDelete(const TArray<UObject*>& InObjectsToDelete);

private:
	/** Type identifier for parameter names */
	TSharedPtr<FParamNamePropertyTypeIdentifier> Identifier;

	/** Registered names for locator fragments */
	TSet<FName> LocatorFragmentEditorNames;

	TArray<FTopLevelAssetPath> SupportedAssetClasses;

	FCollectGraphMenuActionsMulticast OnCollectGraphMenuActionsDelegateImpl;
	FNodeDblClickNotificationMulticast OnNodeDblClickHandlerMulticast;

	TMap<FTopLevelAssetPath, FAssetCompilationHandlerFactoryDelegate> AssetCompilationHandlerFactories;

	TSharedPtr<FAnimNextGraphPanelPinFactoryEditor> GraphPanelPinFactory;
	TSharedPtr<FModuleEventPropertyTypeIdentifier> ModuleEventPropertyTypeIdentifier;
	TSharedPtr<FUAFAssetDataPropertyIdentifier> UAFAssetDataPropertyIdentifier;
	TSharedPtr<FNativeSharedVariablesStructPropertyTypeIdentifier> NativeSharedVariablesStructPropertyTypeIdentifier;

	FTopLevelAssetPath UAFRigVMAssetTopLevelAssetPath;
	FTopLevelAssetPath SystemTopLevelAssetPath;
	FTopLevelAssetPath SharedVariablesTopLevelAssetPath;
	FTopLevelAssetPath NotifyHandlerTopLevelAssetPath;
	
	FOutOfDateAssetCompilation PIE_UAFCompilationHandler;

	FUAFUserDefinedStructListener UserDefinedStructListener;
	FUAFUserDefinedEnumListener UserDefinedEnumListener;

	FDelegateHandle OnInMemoryAssetDeletedHandle;
	FDelegateHandle OnAssetsPreDeleteHandle;

	/** Variables observed to point at a UDS pending deletion. Reconciled when the matching PostDelete fires. */
	TMap<TWeakObjectPtr<UAnimNextVariableEntry>, TWeakObjectPtr<UUserDefinedStruct>> PreDeleteUDSVariableSnapshot;

	friend class FLocatorContext;
};

}
