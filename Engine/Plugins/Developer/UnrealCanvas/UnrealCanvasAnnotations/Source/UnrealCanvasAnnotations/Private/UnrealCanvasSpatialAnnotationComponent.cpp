// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationComponent.h"
#include "UnrealCanvasSpatialAnnotationActor.h"
#include "UnrealCanvasSpatialAnnotationRegistry.h"
#include "UnrealCanvasAnnotationSpawnableLocatorFragment.h"

#include "Components/PrimitiveComponent.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "MovieSceneSequence.h"
#include "SubObjectLocator.h"
#include "UniversalObjectLocatorInitializeParams.h"
#include "UniversalObjectLocatorInitializeResult.h"

namespace
{
	/** How long an unresolved target waits before it is resolved again. */
	constexpr double GUnresolvedTargetRetrySeconds = 1.0;
}

UUnrealCanvasSpatialAnnotationComponent::UUnrealCanvasSpatialAnnotationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	Id = FGuid::NewGuid();
	ApplyGroupColor();
}

void UUnrealCanvasSpatialAnnotationComponent::SetTarget(AActor* Actor, UPrimitiveComponent* Component)
{
	SetTarget(Actor, Component && Component->GetOwner() == Actor ? Component->GetName() : FString());
}

void UUnrealCanvasSpatialAnnotationComponent::SetTarget(AActor* Actor, const FString& ComponentName)
{
	Target.Reset();
	if (Actor)
	{
		// A sequence spawns a new actor each time, so its spawnables are found through the sequence instead.
		FUnrealCanvasAnnotationSpawnableLocatorFragment Spawnable;
		if (Spawnable.Initialize({ Actor, GetOwner() }).Type != UE::UniversalObjectLocator::ELocatorType::Undefined)
		{
			Target.AddFragment<FUnrealCanvasAnnotationSpawnableLocatorFragment>(MoveTemp(Spawnable));
		}
		else
		{
			// The annotation actor's level is the context, so a target in a level instance resolves per instance.
			Target = FUniversalObjectLocator(Actor, GetOwner());
		}
		if (!ComponentName.IsEmpty())
		{
			Target.AddFragment<FSubObjectLocator>(ComponentName);
		}
	}
	RenderPath = HasTarget() ? EUnrealCanvasAnnotationRenderPath::SceneStencil : EUnrealCanvasAnnotationRenderPath::ProxyPass;
	MarkTargetDirty();
}

void UUnrealCanvasSpatialAnnotationComponent::SetSpawnableTarget(UMovieSceneSequence& Sequence, const FGuid& BindingID, int32 BindingIndex, const FString& ComponentName)
{
	FUnrealCanvasAnnotationSpawnableLocatorFragment Spawnable;
	Spawnable.Sequence = &Sequence;
	Spawnable.BindingID = BindingID;
	Spawnable.BindingIndex = BindingIndex;
	Target.Reset();
	Target.AddFragment<FUnrealCanvasAnnotationSpawnableLocatorFragment>(MoveTemp(Spawnable));
	if (!ComponentName.IsEmpty())
	{
		Target.AddFragment<FSubObjectLocator>(ComponentName);
	}
	RenderPath = EUnrealCanvasAnnotationRenderPath::SceneStencil;
	MarkTargetDirty();
}

FString UUnrealCanvasSpatialAnnotationComponent::GetResolvedTargetComponentName()
{
	const UPrimitiveComponent* Component = Cast<UPrimitiveComponent>(GetResolvedTarget());
	return Component ? Component->GetName() : FString();
}

void UUnrealCanvasSpatialAnnotationComponent::ResolveTarget()
{
	bTargetDirty = false;

	// The owner is the context, so each world and each level instance finds its own copy of the target.
	UObject* Resolved = HasTarget() ? Target.SyncFind(GetOwner()) : nullptr;
	if (!Resolved || !IsValid(Resolved) || (!Resolved->IsA<AActor>() && !Resolved->IsA<UPrimitiveComponent>()))
	{
		Resolved = nullptr;
	}

	ResolvedTarget = Resolved;
	NextUnresolvedRetryTime = FPlatformTime::Seconds() + GUnresolvedTargetRetrySeconds;
}

UObject* UUnrealCanvasSpatialAnnotationComponent::GetResolvedTarget()
{
	// A weak pointer that went stale means the target was destroyed or unloaded.
	const bool bStale = !ResolvedTarget.IsValid() && !ResolvedTarget.IsExplicitlyNull();

	// Unresolved targets are retried on a timer too, in case a load event was missed.
	const bool bRetryUnresolved = !ResolvedTarget.IsValid() && FPlatformTime::Seconds() >= NextUnresolvedRetryTime;

	if (bTargetDirty || bStale || bRetryUnresolved)
	{
		ResolveTarget();
	}

	return ResolvedTarget.Get();
}

AActor* UUnrealCanvasSpatialAnnotationComponent::GetResolvedTargetActor()
{
	UObject* Resolved = GetResolvedTarget();

	if (AActor* Actor = Cast<AActor>(Resolved))
	{
		return Actor;
	}

	const UPrimitiveComponent* Component = Cast<UPrimitiveComponent>(Resolved);
	return Component ? Component->GetOwner() : nullptr;
}

void UUnrealCanvasSpatialAnnotationComponent::RefreshTargetMarking()
{
	TInlineComponentArray<UPrimitiveComponent*> Primitives;

	if (UObject* Resolved = GetResolvedTarget())
	{
		if (UPrimitiveComponent* Component = Cast<UPrimitiveComponent>(Resolved))
		{
			Primitives.Add(Component);
		}
		else if (AActor* Actor = Cast<AActor>(Resolved))
		{
			Actor->GetComponents(Primitives);
		}
	}

	// The registry keeps the saved settings, so they outlive the target's component objects.
	UUnrealCanvasSpatialAnnotationRegistry::SetMarkedPrimitives(*this, Primitives, UnrealCanvasAnnotationGroups::StencilValue(Group));
}

void UUnrealCanvasSpatialAnnotationComponent::RestoreTargetMarking()
{
	UUnrealCanvasSpatialAnnotationRegistry::ReleaseMarkedPrimitives(*this);
}

void UUnrealCanvasSpatialAnnotationComponent::OnRegister()
{
	Super::OnRegister();
	MarkTargetDirty();
	UUnrealCanvasSpatialAnnotationRegistry::Add(this);
}

void UUnrealCanvasSpatialAnnotationComponent::OnUnregister()
{
	// Covers removal, undo of the creation and level unload alike.
	RestoreTargetMarking();

	UUnrealCanvasSpatialAnnotationRegistry::Remove(this);
	Super::OnUnregister();
}

#if WITH_EDITOR
void UUnrealCanvasSpatialAnnotationComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	ApplyGroupColor();
	if (AUnrealCanvasSpatialAnnotationActor* Proxy = Cast<AUnrealCanvasSpatialAnnotationActor>(GetOwner()))
	{
		Proxy->SetColor(Color);
	}
}

void UUnrealCanvasSpatialAnnotationComponent::PostEditImport()
{
	Super::PostEditImport();
	Id = FGuid::NewGuid();
	ObjectId = 0;
}

void UUnrealCanvasSpatialAnnotationComponent::PostEditUndo()
{
	Super::PostEditUndo();
	MarkTargetDirty();
}
#endif
