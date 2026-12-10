// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimChooserCompilationHandler.h"

#include "Chooser.h"
#include "UAFAnimChooser.h"
#include "UObject/UObjectGlobals.h"

namespace UE::UAF::ChooserEditor
{

FUAFAnimChooserCompilationHandler::FUAFAnimChooserCompilationHandler(const UObject* InAsset)
	: WeakChooserTable(CastChecked<UUAFAnimChooserTable>(InAsset))
{
	ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddRaw(this, &FUAFAnimChooserCompilationHandler::HandleObjectPropertyChanged);
}

FUAFAnimChooserCompilationHandler::~FUAFAnimChooserCompilationHandler()
{
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
}

void FUAFAnimChooserCompilationHandler::Compile(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, UObject* InAsset)
{
	UUAFAnimChooserTable* ChooserTable = Cast<UUAFAnimChooserTable>(InAsset);
	if (ChooserTable == nullptr)
	{
		return;
	}

	ChooserTable->CompileAll(/*bForce*/true);

	bDirtyForRecompilation = false;
	OnCompileStatusChanged().ExecuteIfBound();

	// Nothing else announces a chooser compile.
	OnAssetCompiled().Broadcast(InWorkspaceEditor, ChooserTable);
}

UE::UAF::Editor::FCompilationResult FUAFAnimChooserCompilationHandler::GetCompilationResult(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, const UObject* InAsset) const
{
	UE::UAF::Editor::FCompilationResult Result;

	const UUAFAnimChooserTable* ChooserTable = Cast<UUAFAnimChooserTable>(InAsset);
	if (ChooserTable != nullptr)
	{
		Result.Status = bDirtyForRecompilation ? UE::UAF::Editor::ECompileStatus::Dirty : UE::UAF::Editor::ECompileStatus::UpToDate;
	}

	return Result;
}

void FUAFAnimChooserCompilationHandler::HandleObjectPropertyChanged(UObject* InObject, FPropertyChangedEvent& InPropertyChangedEvent)
{
	if (bDirtyForRecompilation)
	{
		return;
	}
	
	const UChooserTable* ChooserTable = WeakChooserTable.Get();
	if (ChooserTable && InObject)
	{
		if (InObject == ChooserTable || InObject->IsInOuter(ChooserTable))
		{
			bDirtyForRecompilation = true;
			OnCompileStatusChanged().ExecuteIfBound();
		}
	}
}

}
