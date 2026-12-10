// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notify/UAFNotifyHandlerFactory.h"

#include "Entries/AnimNextEventGraphEntry.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Notify/RigUnit_HandleNotifyEvents.h"
#include "Notify/UAFNotifyHandler.h"
#include "Notify/UAFNotifyHandler_EditorData.h"
#include "RigVMModel/RigVMController.h"
#include "UAFCompilationScope.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFNotifyHandlerFactory)

UUAFNotifyHandlerFactory::UUAFNotifyHandlerFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UUAFNotifyHandler::StaticClass();
}

bool UUAFNotifyHandlerFactory::ConfigureProperties()
{
	return true;
}

UObject* UUAFNotifyHandlerFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn, FName CallingContext)
{
	EObjectFlags FlagsToUse = Flags | RF_Public | RF_Standalone | RF_Transactional | RF_LoadCompleted;
	if (InParent == GetTransientPackage())
	{
		FlagsToUse &= ~RF_Standalone;
	}

	UUAFNotifyHandler* NewAsset = NewObject<UUAFNotifyHandler>(InParent, Class, Name, FlagsToUse);

	UUAFNotifyHandler_EditorData* EditorData = NewObject<UUAFNotifyHandler_EditorData>(NewAsset, TEXT("EditorData"), RF_Transactional);
	NewAsset->EditorData = EditorData;
	EditorData->Initialize(/*bRecompileVM*/false);

	// The four HandleNotify events to create
	UScriptStruct* NotifyEventStructs[] =
	{
		FRigUnit_HandleNotify::StaticStruct(),
		FRigUnit_HandleNotifyBegin::StaticStruct(),
		FRigUnit_HandleNotifyTick::StaticStruct(),
		FRigUnit_HandleNotifyEnd::StaticStruct(),
	};

	// Need to seed event graph with at least event. So use the first one
	UAnimNextEventGraphEntry* GraphEntry = EditorData->AddEventGraph(
		FName(TEXT("EventGraph")), NotifyEventStructs[0], /*bSetupUndoRedo=*/ false);
	check(GraphEntry && GraphEntry->Graph);

	URigVMController* Controller = EditorData->GetController(GraphEntry->Graph);
	check(Controller);

	// Add rest of the events. Users can delete them later if desired.
	for (int32 Index = 1; Index < int32(UE_ARRAY_COUNT(NotifyEventStructs)); ++Index)
	{
		Controller->AddUnitNode(NotifyEventStructs[Index], FRigVMStruct::ExecuteName,
			FVector2D(0.0f, 200.0f * Index), FString(), /*bSetupUndoRedo=*/ false);
	}

	UE::UAF::UncookedOnly::Compilation::RequestAssetCompilation(NewAsset);

	check(!EditorData->bErrorsDuringCompilation);

	return NewAsset;
}
