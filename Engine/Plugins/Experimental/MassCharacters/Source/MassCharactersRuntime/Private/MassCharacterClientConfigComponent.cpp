// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterClientConfigComponent.h"

#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "MassCharacterCVarRegistry.h"
#include "MassCharacterSubsystem.h"
#include "MassCharacterTypes.h"

UMassCharacterClientConfigComponent::UMassCharacterClientConfigComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UMassCharacterClientConfigComponent::BeginPlay()
{
	Super::BeginPlay();

	// Server side is a passive RPC target; nothing to bind.
	const APlayerController* OwnerPC = Cast<APlayerController>(GetOwner());
	if (OwnerPC == nullptr || !OwnerPC->IsLocalController())
	{
		return;
	}

	for (FName Prefix : FMassCharacterCVarRegistry::GetRegisteredPrefixes())
	{
		BindCVarsForPrefix(Prefix);
		PushPrefixConfigToServer(Prefix);
	}

	PrefixRegisteredHandle = FMassCharacterCVarRegistry::OnPrefixRegistered().AddUObject(
		this, &UMassCharacterClientConfigComponent::OnPrefixRegistered);
}

void UMassCharacterClientConfigComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (PrefixRegisteredHandle.IsValid())
	{
		FMassCharacterCVarRegistry::OnPrefixRegistered().Remove(PrefixRegisteredHandle);
		PrefixRegisteredHandle.Reset();
	}

	UnbindAllCVars();

	Super::EndPlay(EndPlayReason);
}

void UMassCharacterClientConfigComponent::OnPrefixRegistered()
{
	// New prefix may have appeared (Game Feature activation). Bind any prefixes we don't already track.
	for (FName Prefix : FMassCharacterCVarRegistry::GetRegisteredPrefixes())
	{
		if (BoundCVarsByPrefix.Contains(Prefix))
		{
			continue;
		}
		BindCVarsForPrefix(Prefix);
		PushPrefixConfigToServer(Prefix);
	}
}

void UMassCharacterClientConfigComponent::BindCVarsForPrefix(FName Prefix)
{
	if (BoundCVarsByPrefix.Contains(Prefix))
	{
		return;
	}

	const TArray<FMassCharacterCVarRegistry::FFieldDescriptor>& Fields = FMassCharacterCVarRegistry::GetFields();
	TArray<FBoundCVar>& Bound = BoundCVarsByPrefix.Add(Prefix);
	Bound.SetNum(Fields.Num());

	IConsoleManager& ConsoleManager = IConsoleManager::Get();
	for (int32 FieldIndex = 0; FieldIndex < Fields.Num(); ++FieldIndex)
	{
		const FString FullName = FMassCharacterCVarRegistry::BuildCVarName(Prefix, Fields[FieldIndex].FieldName);
		IConsoleVariable* CVar = ConsoleManager.FindConsoleVariable(*FullName);
		if (CVar == nullptr)
		{
			continue;
		}
		Bound[FieldIndex].CVar = CVar;
		Bound[FieldIndex].Handle = CVar->OnChangedDelegate().AddLambda(
			[WeakThis = TWeakObjectPtr<UMassCharacterClientConfigComponent>(this), Prefix](IConsoleVariable* CVarInner)
			{
				if (UMassCharacterClientConfigComponent* Self = WeakThis.Get())
				{
					Self->OnCvarChanged(CVarInner, Prefix);
				}
			});
	}
}

void UMassCharacterClientConfigComponent::UnbindAllCVars()
{
	for (TPair<FName, TArray<FBoundCVar>>& Pair : BoundCVarsByPrefix)
	{
		for (FBoundCVar& Entry : Pair.Value)
		{
			if (Entry.CVar != nullptr && Entry.Handle.IsValid())
			{
				Entry.CVar->OnChangedDelegate().Remove(Entry.Handle);
			}
		}
	}
	BoundCVarsByPrefix.Reset();
}

void UMassCharacterClientConfigComponent::OnCvarChanged(IConsoleVariable* /*unused*/, FName Prefix)
{
	PushPrefixConfigToServer(Prefix);
}

void UMassCharacterClientConfigComponent::PushPrefixConfigToServer(FName Prefix)
{
	const TArray<FBoundCVar>* Bound = BoundCVarsByPrefix.Find(Prefix);
	if (Bound == nullptr)
	{
		return;
	}

	const TArray<FMassCharacterCVarRegistry::FFieldDescriptor>& Fields = FMassCharacterCVarRegistry::GetFields();
	FMassCharacterClientConfig Config;
	for (int32 FieldIndex = 0; FieldIndex < Fields.Num(); ++FieldIndex)
	{
		IConsoleVariable* CVar = (*Bound)[FieldIndex].CVar;
		if (CVar == nullptr)
		{
			continue;
		}

		FMassCharacterCVarRegistry::ReadCVarIntoConfig(Fields[FieldIndex], CVar, Config);

		if (!Fields[FieldIndex].bMaskGated)
		{
			continue;
		}

		// Only mark the field as an override when the cvar has been explicitly Set above the
		// constructor-default priority. Trait-seeded defaults (RegisterPrefix's Set at
		// SetByConstructor) leave the priority at Constructor, so they aren't reported as overrides.
		const uint32 SetBy = CVar->GetFlags() & ECVF_SetByMask;
		if (SetBy != ECVF_SetByConstructor)
		{
			Config.SetFieldsMask |= FMassCharacterCVarRegistry::FieldBit(FieldIndex);
		}
	}

	Server_SetConfig(Prefix, Config);
}

void UMassCharacterClientConfigComponent::Server_SetConfig_Implementation(FName Prefix, FMassCharacterClientConfig Config)
{
	APlayerController* OwnerPC = Cast<APlayerController>(GetOwner());
	if (OwnerPC == nullptr)
	{
		return;
	}

	UWorld* World = OwnerPC->GetWorld();
	UMassCharacterSubsystem* Subsystem = World ? World->GetSubsystem<UMassCharacterSubsystem>() : nullptr;
	if (Subsystem == nullptr)
	{
		UE_LOGF(LogMassCharacters, Warning, "Server_SetConfig: no UMassCharacterSubsystem available; dropping payload from %ls.", *GetNameSafe(OwnerPC));
		return;
	}

	Subsystem->SetClientConfig(OwnerPC, Prefix, Config);
}
