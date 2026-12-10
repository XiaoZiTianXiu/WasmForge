// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction)

#if WITH_EDITOR
FString FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction::GetDisplayName() const
{
	return StaticStruct()->GetDisplayNameText().ToString();
}
#endif

void FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction::OnAddDependency(const UE::UAF::FModuleDependencyContext& InContext) const
{
	UActorComponent* AnimNextComponent = Cast<UActorComponent>(InContext.Object);
	if(AnimNextComponent == nullptr)
	{
		UE_LOGF(LogAnimation, Warning, "FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction: Could not add dependency for component of class [%ls] - UAF Component is not valid.", *GetNameSafe(ComponentClass));
		return;
	}

	AActor* Actor = AnimNextComponent->GetOwner();
	if(Actor == nullptr)
	{
		UE_LOGF(LogAnimation, Warning, "FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction: Could not add dependency for component of class [%ls] - UAF Component has no valid owner.", *GetNameSafe(ComponentClass));
		return;
	}

	UActorComponent* TargetComponent = Actor->GetComponentByClass(ComponentClass);
	if(TargetComponent == nullptr)
	{
		UE_LOGF(LogAnimation, Log, "FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction: Could not add dependency for component of class [%ls] - [%ls] does not have that component.",
			*GetNameSafe(ComponentClass), *Actor->GetName());
		return;
	}

	// AddPrerequisite silently drops a link to a tick function that cannot tick, so the event would run in any order against
	// the component. Some components do their work in other tick functions (e.g. UMoverComponent, which needs the
	// Mover Component Tick Functions dependency instead).
	if(!TargetComponent->PrimaryComponentTick.bCanEverTick)
	{
		UE_LOGF(LogAnimation, Warning, "FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction: Dependency on component [%ls] of class [%ls] has no effect - its primary tick function never ticks. Depend on the tick function that does its work instead.",
			*TargetComponent->GetPathName(), *GetNameSafe(ComponentClass));
		return;
	}

	if(Ordering == EAnimNextModuleEventDependencyOrdering::Before)
	{
		InContext.TickFunction.AddPrerequisite(TargetComponent, TargetComponent->PrimaryComponentTick);
	}
	else
	{
		TargetComponent->PrimaryComponentTick.AddPrerequisite(AnimNextComponent, InContext.TickFunction);
	}
}

void FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction::OnRemoveDependency(const UE::UAF::FModuleDependencyContext& InContext) const
{
	UActorComponent* AnimNextComponent = Cast<UActorComponent>(InContext.Object);
	if(AnimNextComponent == nullptr)
	{
		UE_LOGF(LogAnimation, Warning, "FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction: Could not remove dependency for component of class [%ls] - UAF Component is not valid.", *GetNameSafe(ComponentClass));
		return;
	}

	AActor* Actor = AnimNextComponent->GetOwner();
	if(Actor == nullptr)
	{
		UE_LOGF(LogAnimation, Warning, "FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction: Could not remove dependency for component of class [%ls] - UAF Component has no valid owner.", *GetNameSafe(ComponentClass));
		return;
	}

	UActorComponent* TargetComponent = Actor->GetComponentByClass(ComponentClass);
	if(TargetComponent == nullptr)
	{
		UE_LOGF(LogAnimation, Log, "FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction: Could not remove dependency for component of class [%ls] - [%ls] does not have that component.",
			*GetNameSafe(ComponentClass), *Actor->GetName());
		return;
	}

	if(Ordering == EAnimNextModuleEventDependencyOrdering::Before)
	{
		InContext.TickFunction.RemovePrerequisite(TargetComponent, TargetComponent->PrimaryComponentTick);
	}
	else
	{
		TargetComponent->PrimaryComponentTick.RemovePrerequisite(AnimNextComponent, InContext.TickFunction);
	}
}
