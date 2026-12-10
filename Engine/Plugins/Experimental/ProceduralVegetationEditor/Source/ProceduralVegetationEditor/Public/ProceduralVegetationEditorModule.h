// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetRegistration.h"

class UProceduralVegetation;
class AActor;
class FUICommandList;
class FExtender;
struct FToolMenuContext;

namespace PVEditor
{
	extern const FName MessageLogName;
};

DECLARE_LOG_CATEGORY_EXTERN(LogProceduralVegetationEditor, Log, All);

class PROCEDURALVEGETATIONEDITOR_API FProceduralVegetationEditorModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	/** IModuleInterface implementation end */

private:
	// Owned by the module rather than the subsystem: Live Coding can replace the subsystem object without calling Initialize.
	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
	TSharedPtr<class IFabWorkflowFactory> MegaSeedImportWorkflowFactory;
	FDelegateHandle LevelEditorExtenderDelegateHandle;
	
	void RegisterMenus();
	void ExecuteOpenInPVEditor(const FToolMenuContext& InContext);
	bool CanExecuteOpenInPVEditor(const FToolMenuContext& InContext);

	void RegisterLevelEditorMenuExtension();
	void UnregisterLevelEditorMenuExtension();
	void RegisterPinColorAndIcons();
	void UnregisterPinColorAndIcons();

	static TSharedRef<FExtender> OnExtendLevelEditorActorSelectionMenu(const TSharedRef<FUICommandList> InCommandList, TArray<AActor*> InSelectedActors);
	static void ExecuteOpenInPVEditorOnSelectedActors();
	static UProceduralVegetation* GetProceduralVegetationFromAsset(UObject* InObject);
	static UProceduralVegetation* GetProceduralVegetationFromActor(AActor* InActor);
};
