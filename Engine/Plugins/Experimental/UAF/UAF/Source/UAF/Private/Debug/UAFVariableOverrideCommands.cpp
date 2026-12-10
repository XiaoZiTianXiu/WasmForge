// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/UAFVariableOverridesDefs.h"

#if UAF_VARIABLE_OVERRIDES_ENABLED

#include "Component/AnimNextComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "UAFLogging.h"
#include "UObject/UObjectIterator.h"
#include "Variables/AnimNextVariableReference.h"

namespace UE::UAF::Debug
{

namespace Private
{

// A component worth naming from the console: live, in a world, and not an archetype
static bool IsDebuggableComponent(const UUAFComponent* InComponent)
{
	return InComponent != nullptr
		&& IsValid(InComponent)
		&& !InComponent->HasAnyFlags(RF_ClassDefaultObject)
		&& InComponent->GetWorld() != nullptr;
}

// Formats candidates for an ambiguity message, one indented path per line
static FString DescribeCandidates(TConstArrayView<UObject*> InCandidates)
{
	FString Description;
	for (const UObject* Candidate : InCandidates)
	{
		Description += FString::Printf(TEXT("\n    %s"), *Candidate->GetPathName());
	}
	return Description;
}

// Components live in whichever worlds are currently ticking, so the search is over live objects
// rather than a registry.
//
// Three ways to name a target, tried most specific first, because a human at the console and the
// editor want different things. The editor hands over the component path it already knows; a
// human usually knows only the actor and wants whatever UAF component is on it.
//   1. the component's own name, or Actor.Component
//   2. an actor's name, resolving to the first UAF component on that actor
//   3. any substring of the component's full path
// Ambiguity is reported within whichever of these matched, rather than silently picking one.
static UUAFComponent* FindComponentByName(FStringView InName, FString& OutError)
{
	TArray<UObject*> ComponentNameMatches;
	TArray<UObject*> ActorNameMatches;
	TArray<UObject*> PathMatches;

	for (TObjectIterator<UUAFComponent> It; It; ++It)
	{
		UUAFComponent* Component = *It;
		if (!IsDebuggableComponent(Component))
		{
			continue;
		}

		const FString ComponentName = Component->GetName();
		AActor* Owner = Component->GetTypedOuter<AActor>();
		const FString QualifiedName = Owner != nullptr ? FString::Printf(TEXT("%s.%s"), *Owner->GetName(), *ComponentName) : ComponentName;

		if (ComponentName == InName || QualifiedName == InName)
		{
			ComponentNameMatches.AddUnique(Component);
		}
		else if (Owner != nullptr && Owner->GetName() == InName)
		{
			// Collected as actors, so several UAF components on one actor count once
			ActorNameMatches.AddUnique(Owner);
		}
		else if (Component->GetPathName().Contains(InName))
		{
			PathMatches.Add(Component);
		}
	}

	auto ResolveSingle = [&InName, &OutError](TConstArrayView<UObject*> InMatches, const TCHAR* InWhat) -> UObject*
	{
		if (InMatches.Num() > 1)
		{
			OutError = FString::Printf(TEXT("'%.*s' matches %d %s:%s"), InName.Len(), InName.GetData(), InMatches.Num(), InWhat, *DescribeCandidates(InMatches));
			return nullptr;
		}
		return InMatches[0];
	};

	if (!ComponentNameMatches.IsEmpty())
	{
		return Cast<UUAFComponent>(ResolveSingle(ComponentNameMatches, TEXT("components")));
	}

	if (!ActorNameMatches.IsEmpty())
	{
		AActor* Actor = Cast<AActor>(ResolveSingle(ActorNameMatches, TEXT("actors")));
		if (Actor == nullptr)
		{
			return nullptr;
		}

		// Filtered rather than taking FindComponentByClass, which would happily return a
		// component that is mid-teardown or otherwise not debuggable
		TArray<UUAFComponent*> ActorComponents;
		Actor->GetComponents(ActorComponents);
		ActorComponents.RemoveAll([](const UUAFComponent* InComponent) { return !IsDebuggableComponent(InComponent); });

		if (ActorComponents.IsEmpty())
		{
			// The actor matched via a component outered to it, but the actor does not own that
			// component (never registered). Nothing here is worth overriding.
			OutError = FString::Printf(TEXT("Actor '%.*s' owns no usable UAF component"), InName.Len(), InName.GetData());
			return nullptr;
		}

		if (ActorComponents.Num() > 1)
		{
			// Naming the actor is a convenience for the common single-component case. Say which
			// one was taken so a silently-ignored override on the other is not a mystery.
			UE_LOGF(LogAnimation, Display, "'%.*ls' has %d UAF components, using %ls. Name the component to pick another.",
				InName.Len(), InName.GetData(), ActorComponents.Num(), *ActorComponents[0]->GetPathName());
		}

		return ActorComponents[0];
	}

	if (!PathMatches.IsEmpty())
	{
		return Cast<UUAFComponent>(ResolveSingle(PathMatches, TEXT("components")));
	}

	OutError = FString::Printf(TEXT("No UAF component or actor matching '%.*s'"), InName.Len(), InName.GetData());
	return nullptr;
}

static void SetOverrideVariable(const TArray<FString>& InArgs)
{
	if (InArgs.Num() != 3)
	{
		UE_LOGF(LogAnimation, Display, "Usage: UAF.SetOverrideVariable <ObjectName> <PropertyPath> <Value>");
		return;
	}

	FString Error;
	UUAFComponent* Component = FindComponentByName(InArgs[0], Error);
	if (Component == nullptr)
	{
		UE_LOGF(LogAnimation, Warning, "SetOverrideVariable: %ls", *Error);
		return;
	}

	if (!Component->SetVariableOverride(InArgs[1], InArgs[2], Error))
	{
		UE_LOGF(LogAnimation, Warning, "SetOverrideVariable: %ls", *Error);
		return;
	}

	UE_LOGF(LogAnimation, Display, "SetOverrideVariable: %ls '%ls' = %ls", *Component->GetPathName(), *InArgs[1], *InArgs[2]);
}

static void ClearOverrideVariable(const TArray<FString>& InArgs)
{
	if (InArgs.Num() != 2)
	{
		UE_LOGF(LogAnimation, Display, "Usage: UAF.ClearOverrideVariable <ObjectName> <PropertyPath>");
		return;
	}

	FString Error;
	UUAFComponent* Component = FindComponentByName(InArgs[0], Error);
	if (Component == nullptr)
	{
		UE_LOGF(LogAnimation, Warning, "ClearOverrideVariable: %ls", *Error);
		return;
	}

	if (!Component->ClearVariableOverride(InArgs[1]))
	{
		UE_LOGF(LogAnimation, Warning, "ClearOverrideVariable: no override on '%ls' matching '%ls'", *Component->GetPathName(), *InArgs[1]);
		return;
	}

	UE_LOGF(LogAnimation, Display, "ClearOverrideVariable: %ls '%ls'", *Component->GetPathName(), *InArgs[1]);
}

static void ClearOverrideVariables(const TArray<FString>& InArgs)
{
	// With no object named, clear everything: the usual reason to reach for this is to get a
	// level back to normal without having to remember what was overridden where
	if (InArgs.IsEmpty())
	{
		int32 NumCleared = 0;
		for (TObjectIterator<UUAFComponent> It; It; ++It)
		{
			UUAFComponent* Component = *It;
			if (IsValid(Component) && Component->HasVariableOverrides())
			{
				Component->ClearVariableOverrides();
				++NumCleared;
			}
		}

		UE_LOGF(LogAnimation, Display, "ClearOverrideVariables: cleared %d component(s)", NumCleared);
		return;
	}

	FString Error;
	UUAFComponent* Component = FindComponentByName(InArgs[0], Error);
	if (Component == nullptr)
	{
		UE_LOGF(LogAnimation, Warning, "ClearOverrideVariables: %ls", *Error);
		return;
	}

	Component->ClearVariableOverrides();

	UE_LOGF(LogAnimation, Display, "ClearOverrideVariables: cleared %ls", *Component->GetPathName());
}

static void ListOverrideVariables(const TArray<FString>& InArgs)
{
	auto LogComponentOverrides = [](const UUAFComponent* InComponent)
	{
		UE_LOGF(LogAnimation, Display, "%ls", *InComponent->GetPathName());
		InComponent->ForEachVariableOverride([](const FAnimNextVariableReference& InVariable, EUAFVariableScope InScope, const FString& InValue)
		{
			const UObject* SourceObject = InVariable.GetObject().Get();
			UE_LOGF(LogAnimation, Display, "    %ls.%ls = %ls [%ls]",
				SourceObject != nullptr ? *SourceObject->GetName() : TEXT("?"),
				*InVariable.GetName().ToString(),
				*InValue,
				*UEnum::GetDisplayValueAsText(InScope).ToString());
		});
	};

	if (!InArgs.IsEmpty())
	{
		FString Error;
		const UUAFComponent* Component = FindComponentByName(InArgs[0], Error);
		if (Component == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "ListOverrideVariables: %ls", *Error);
			return;
		}

		LogComponentOverrides(Component);
		return;
	}

	int32 NumComponents = 0;
	for (TObjectIterator<UUAFComponent> It; It; ++It)
	{
		const UUAFComponent* Component = *It;
		if (IsValid(Component) && Component->HasVariableOverrides())
		{
			LogComponentOverrides(Component);
			++NumComponents;
		}
	}

	if (NumComponents == 0)
	{
		UE_LOGF(LogAnimation, Display, "ListOverrideVariables: no overrides set");
	}
}

} // end namespace Private

static FAutoConsoleCommand GSetOverrideVariableCommand(
	TEXT("UAF.SetOverrideVariable"),
	TEXT("Stomp a UAF variable's value on a running component.\n")
	TEXT("Usage: UAF.SetOverrideVariable <ObjectName> <PropertyPath> <Value>\n")
	TEXT("  ObjectName   - actor name (uses its first UAF component), component name,\n")
	TEXT("                 Actor.Component, or part of the component's full path\n")
	TEXT("  PropertyPath - variable name, or Asset.Variable to disambiguate\n")
	TEXT("  Value        - the value as text; quote it if it contains spaces\n")
	TEXT("The override is re-applied every frame until cleared, so it holds against gameplay writes."),
	FConsoleCommandWithArgsDelegate::CreateStatic(&Private::SetOverrideVariable));

static FAutoConsoleCommand GClearOverrideVariableCommand(
	TEXT("UAF.ClearOverrideVariable"),
	TEXT("Remove one UAF variable override.\n")
	TEXT("Usage: UAF.ClearOverrideVariable <ObjectName> <PropertyPath>"),
	FConsoleCommandWithArgsDelegate::CreateStatic(&Private::ClearOverrideVariable));

static FAutoConsoleCommand GClearOverrideVariablesCommand(
	TEXT("UAF.ClearOverrideVariables"),
	TEXT("Remove every UAF variable override on a component, or on all components when given no argument.\n")
	TEXT("Usage: UAF.ClearOverrideVariables [ObjectName]"),
	FConsoleCommandWithArgsDelegate::CreateStatic(&Private::ClearOverrideVariables));

static FAutoConsoleCommand GListOverrideVariablesCommand(
	TEXT("UAF.ListOverrideVariables"),
	TEXT("List UAF variable overrides on a component, or on all components when given no argument.\n")
	TEXT("Usage: UAF.ListOverrideVariables [ObjectName]"),
	FConsoleCommandWithArgsDelegate::CreateStatic(&Private::ListOverrideVariables));

} // end namespace UE::UAF::Debug

#endif // UAF_VARIABLE_OVERRIDES_ENABLED
