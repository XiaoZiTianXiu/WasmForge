// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notifies/UAFSetVariableNotifyState.h"

#include "Handlers/UAFSetVariableNotifyHandler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFSetVariableNotifyState)

UUAFSetVariableNotifyState::UUAFSetVariableNotifyState(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Handler = GetMutableDefault<UUAFSetVariableNotifyHandler>();

#if WITH_EDITORONLY_DATA
	NotifyColor = FColor(200, 150, 110, 255);
#endif
}

FString UUAFSetVariableNotifyState::GetNotifyName_Implementation() const
{
	if (!Variable.IsNone())
	{
		return FString::Printf(TEXT("Set %s"), *Variable.GetName().ToString());
	}
	return Super::GetNotifyName_Implementation();
}

#if WITH_EDITOR
void UUAFSetVariableNotifyState::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetMemberPropertyName() != GET_MEMBER_NAME_CHECKED(UUAFSetVariableNotifyState, Variable))
	{
		return;
	}

	const FProperty* VarProp = Variable.ResolveProperty();
	if (!VarProp)
	{
		Value.Reset();
		return;
	}

	// Reshape Value to a single property matching the variable's type, keeping any existing value
	FPropertyBagPropertyDesc NewDesc(Variable.GetName(), VarProp);
	FInstancedPropertyBag TempBag;
	TempBag.AddProperties({ NewDesc });
	Value.MigrateToNewBagInstance(TempBag);
}
#endif // WITH_EDITOR
