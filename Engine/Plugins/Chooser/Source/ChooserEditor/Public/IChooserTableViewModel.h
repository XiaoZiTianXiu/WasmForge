// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Misc/NotifyHook.h"
#include "ToolMenus.h"

#include "IChooserTableViewModel.generated.h"

#define UE_API CHOOSEREDITOR_API

class FUICommandList;
class UChooserTable;

namespace UE::ChooserEditor
{
	

DECLARE_DELEGATE_OneParam(FShowDetails, const TArray<UObject*>&);
DECLARE_DELEGATE_OneParam(FOpenObject, UObject*);

class IChooserTableViewModel : public TSharedFromThis<IChooserTableViewModel>, public FNotifyHook
{
public:
	virtual ~IChooserTableViewModel() {}

	virtual void SetShowDetailsDelegate(FShowDetails InShowDetailsDelegate) = 0;
	virtual void SetOpenObjectDelegate(FOpenObject InOpenObjectDelegate) = 0;
	virtual void RegisterMenus(TSharedPtr<FUICommandList> CommandList) = 0;

	virtual const UChooserTable* GetRootChooser() const = 0;
	virtual UChooserTable* GetRootChooser() = 0;
	virtual UChooserTable* GetChooser() = 0;
	virtual const UChooserTable* GetChooser() const = 0;
	virtual void SetChooser(UChooserTable* Chooser) = 0;

	virtual void RefreshAll() = 0;
	virtual void AutoPopulateAll() = 0;
	virtual void SelectRootProperties() = 0;
	
	static UE_API const FName ChooserToolbarName;
};

}
	
UCLASS()
class UChooserEditorToolMenuContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<UE::ChooserEditor::IChooserTableViewModel> ViewModel;
};

#undef UE_API
