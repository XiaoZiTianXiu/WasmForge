// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMTrait_ModuleEventDependency_MoverComponentTickFunctions.h"
#include "MoverComponent.h"

#if WITH_EDITOR
FString FRigVMTrait_ModuleEventDependency_MoverComponentTickFunctions::GetDisplayName() const
{
	return StaticStruct()->GetDisplayNameText().ToString();
}
#endif // WITH_EDITOR

void FRigVMTrait_ModuleEventDependency_MoverComponentTickFunctions::OnAddDependency(const UE::UAF::FModuleDependencyContext& InContext) const
{
	UActorComponent* AnimNextComponent = Cast<UActorComponent>(InContext.Object);
	if (AnimNextComponent == nullptr)
	{
		return;
	}

	AActor* Actor = AnimNextComponent->GetOwner();
	if (Actor == nullptr)
	{
		return;
	}

	UMoverComponent* MoverComponent = Actor->FindComponentByClass<UMoverComponent>();
	if (MoverComponent == nullptr)
	{
		return;
	}

	const FMoverTickFunctionRef MoverPhaseRef = MoverComponent->FindTickFunction(DependentMoverTickPhase);
	if (MoverPhaseRef.IsValid())
	{
		// How should Mover tick be ordered, relative to the module function?
		if (Ordering == EAnimNextModuleEventDependencyOrdering::Before)
		{
			MoverPhaseRef.AddLaterTickFunction(InContext.TickFunction); // Mover tick goes first
		}
		else
		{
			MoverPhaseRef.AddEarlierTickFunction(AnimNextComponent, InContext.TickFunction); // InContext.TickFunction goes first
		}
	}
}


void FRigVMTrait_ModuleEventDependency_MoverComponentTickFunctions::OnRemoveDependency(const UE::UAF::FModuleDependencyContext& InContext) const
{
	UActorComponent* AnimNextComponent = Cast<UActorComponent>(InContext.Object);
	if (AnimNextComponent == nullptr)
	{
		return;
	}

	AActor* Actor = AnimNextComponent->GetOwner();
	if (Actor == nullptr)
	{
		return;
	}

	UMoverComponent* MoverComponent = Actor->FindComponentByClass<UMoverComponent>();
	if (MoverComponent == nullptr)
	{
		return;
	}

	const FMoverTickFunctionRef MoverPhaseRef = MoverComponent->FindTickFunction(DependentMoverTickPhase);
	if (MoverPhaseRef.IsValid())
	{
		// How should Mover tick be ordered, relative to the module function?
		if (Ordering == EAnimNextModuleEventDependencyOrdering::Before)
		{
			MoverPhaseRef.RemoveLaterTickFunction(InContext.TickFunction);
		}
		else
		{
			MoverPhaseRef.RemoveEarlierTickFunction(AnimNextComponent, InContext.TickFunction);
		}
	}
}