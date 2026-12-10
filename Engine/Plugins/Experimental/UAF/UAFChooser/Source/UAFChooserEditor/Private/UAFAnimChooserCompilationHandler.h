// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "IAssetCompilationHandler.h"
#include "UObject/WeakObjectPtr.h"

class UChooserTable;
struct FPropertyChangedEvent;

namespace UE::UAF::ChooserEditor
{

// Compilation handler for UAF anim chooser tables.
// Chooser tables carry no RigVM, so this implements the handler interface directly rather than deriving from
// UE::UAF::Editor::FAssetCompilationHandler, which requires a UUAFRigVMAsset.
class FUAFAnimChooserCompilationHandler : public UE::UAF::Editor::IAssetCompilationHandler
{
public:
	explicit FUAFAnimChooserCompilationHandler(const UObject* InAsset);
	virtual ~FUAFAnimChooserCompilationHandler() override;

private:
	// IAssetCompilationHandler interface
	virtual void Compile(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, UObject* InAsset) override;
	virtual UE::UAF::Editor::FCompilationResult GetCompilationResult(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, const UObject* InAsset) const override;

	// Rows, columns, nested choosers and nested objects are all outered to the chooser asset, so a single
	// property-change hook covers every edit which can invalidate the compiled bindings.
	void HandleObjectPropertyChanged(UObject* InObject, FPropertyChangedEvent& InPropertyChangedEvent);

	TWeakObjectPtr<const UChooserTable> WeakChooserTable;

	FDelegateHandle ObjectPropertyChangedHandle;

	// Chooser tables are compiled by UChooserTable::PostLoad, so a freshly opened asset starts up to date
	bool bDirtyForRecompilation = false;
};

}
