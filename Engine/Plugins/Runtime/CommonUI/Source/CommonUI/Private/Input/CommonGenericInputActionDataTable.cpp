// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/CommonGenericInputActionDataTable.h"
#include "CommonUITypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CommonGenericInputActionDataTable)

UCommonGenericInputActionDataTable::UCommonGenericInputActionDataTable()
{
	RowStruct = FCommonInputActionDataBase::StaticStruct();
}

void UCommonGenericInputActionDataTable::PostLoad()
{
	Super::PostLoad();

	TArray<UClass*> ProcessorClasses;
	GetDerivedClasses(UCommonInputActionDataProcessor::StaticClass(), ProcessorClasses, false);

	for (UClass* ProcessorClass : ProcessorClasses)
	{
		if (UCommonInputActionDataProcessor* ProcessorCDO = Cast<UCommonInputActionDataProcessor>(ProcessorClass->GetDefaultObject()))
		{
			ProcessorCDO->ProcessInputActions(this);
		}
	}
}

void UCommonInputActionDataProcessor::ProcessInputActions(UCommonGenericInputActionDataTable* InputActionDataTable)
{
}

