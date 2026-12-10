// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineComponentLocator.h"

#include "Components/ChildActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/StringConv.h"
#include "GameFramework/Actor.h"
#include "Misc/StringBuilder.h"
#include "UObject/UnrealType.h"
#include "UniversalObjectLocatorFragmentTypeHandle.h"
#include "UniversalObjectLocatorInitializeParams.h"
#include "UniversalObjectLocatorInitializeResult.h"
#include "UniversalObjectLocatorResolveParams.h"
#include "UniversalObjectLocatorStringParams.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineComponentLocator)

namespace UE::AnimGenOffline::Private
{
	static UActorComponent* ResolveNamedComponent(const AActor& Actor, FName Name)
	{
		if (const FObjectPropertyBase* Property = FindFProperty<FObjectPropertyBase>(Actor.GetClass(), Name))
		{
			UActorComponent* Component = Cast<UActorComponent>(Property->GetObjectPropertyValue_InContainer(&Actor));
			return Component && Component->GetOwner() == &Actor ? Component : nullptr;
		}

		UActorComponent* Result = nullptr;
		for (UActorComponent* Component : Actor.GetComponents())
		{
			if (Component && Component->GetFName() == Name && Component->CreationMethod != EComponentCreationMethod::UserConstructionScript)
			{
				if (Result)
				{
					return nullptr;
				}
				Result = Component;
			}
		}
		return Result;
	}

	static FName GetComponentIdentity(const UActorComponent& Component)
	{
		const AActor* Owner = Component.GetOwner();
		if (!Owner)
		{
			return NAME_None;
		}
		for (TFieldIterator<FObjectPropertyBase> Property(Owner->GetClass()); Property; ++Property)
		{
			if (Property->GetObjectPropertyValue_InContainer(Owner) == &Component)
			{
				return Property->GetFName();
			}
		}
		return Component.CreationMethod == EComponentCreationMethod::UserConstructionScript ? NAME_None : Component.GetFName();
	}
}

UE::UniversalObjectLocator::TFragmentTypeHandle<FAnimGenOfflineComponentLocator> FAnimGenOfflineComponentLocator::FragmentType;

bool FAnimGenOfflineComponentLocator::IsEmpty() const
{
	return ComponentPath.IsEmpty();
}

bool FAnimGenOfflineComponentLocator::InitializeFromComponent(const AActor& Actor, const USkeletalMeshComponent& Component)
{
	ComponentPath.Reset();
	const UActorComponent* CurrentComponent = &Component;
	for (int32 ParentDepth = 0; CurrentComponent && ParentDepth < 64; ++ParentDepth)
	{
		const FName Identity = UE::AnimGenOffline::Private::GetComponentIdentity(*CurrentComponent);
		if (Identity.IsNone())
		{
			break;
		}
		ComponentPath.Insert(Identity, 0);
		const AActor* Owner = CurrentComponent->GetOwner();
		if (Owner == &Actor)
		{
			if (ResolveComponent(Actor) == &Component)
			{
				return true;
			}
			break;
		}
		CurrentComponent = Owner ? Owner->GetParentComponent() : nullptr;
	}
	ComponentPath.Reset();
	return false;
}

USkeletalMeshComponent* FAnimGenOfflineComponentLocator::ResolveComponent(const AActor& Actor) const
{
	const AActor* CurrentActor = &Actor;
	for (int32 PathIndex = 0; PathIndex < ComponentPath.Num(); ++PathIndex)
	{
		if (!CurrentActor)
		{
			return nullptr;
		}
		UActorComponent* Component = UE::AnimGenOffline::Private::ResolveNamedComponent(*CurrentActor, ComponentPath[PathIndex]);
		if (PathIndex == ComponentPath.Num() - 1)
		{
			return Cast<USkeletalMeshComponent>(Component);
		}
		const UChildActorComponent* ChildComponent = Cast<UChildActorComponent>(Component);
		CurrentActor = ChildComponent ? ChildComponent->GetChildActor() : nullptr;
	}
	return nullptr;
}

UE::UniversalObjectLocator::FResolveResult FAnimGenOfflineComponentLocator::Resolve(const UE::UniversalObjectLocator::FResolveParams& Params) const
{
	const AActor* Actor = Cast<AActor>(Params.Context);
	return UE::UniversalObjectLocator::FResolveResultData(Actor ? ResolveComponent(*Actor) : nullptr);
}

UE::UniversalObjectLocator::FInitializeResult FAnimGenOfflineComponentLocator::Initialize(const UE::UniversalObjectLocator::FInitializeParams& Params)
{
	const AActor* Actor = Cast<AActor>(Params.Context);
	const USkeletalMeshComponent* Component = Cast<USkeletalMeshComponent>(Params.Object);
	if (Actor && Component && InitializeFromComponent(*Actor, *Component))
	{
		return UE::UniversalObjectLocator::FInitializeResult::Relative(Params.Context);
	}
	return UE::UniversalObjectLocator::FInitializeResult::Failure();
}

void FAnimGenOfflineComponentLocator::ToString(FStringBuilderBase& OutStringBuilder) const
{
	for (int32 PathIndex = 0; PathIndex < ComponentPath.Num(); ++PathIndex)
	{
		if (PathIndex > 0)
		{
			OutStringBuilder.AppendChar(TEXT('/'));
		}
		ComponentPath[PathIndex].AppendString(OutStringBuilder);
	}
}

UE::UniversalObjectLocator::FParseStringResult FAnimGenOfflineComponentLocator::TryParseString(FStringView InString, const UE::UniversalObjectLocator::FParseStringParams& Params)
{
	ComponentPath.Reset();
	TArray<FString> Names;
	FString(InString).ParseIntoArray(Names, TEXT("/"), false);
	ComponentPath.Reserve(Names.Num());
	for (const FString& Name : Names)
	{
		if (Name.IsEmpty() || FName(*Name).IsNone())
		{
			ComponentPath.Reset();
			return UE::UniversalObjectLocator::FParseStringResult();
		}
		ComponentPath.Add(FName(*Name));
	}
	return Names.IsEmpty() ? UE::UniversalObjectLocator::FParseStringResult() : UE::UniversalObjectLocator::FParseStringResult().Success(InString.Len());
}

uint32 FAnimGenOfflineComponentLocator::ComputePriority(const UObject* Object, const UObject* Context)
{
	return 0;
}
