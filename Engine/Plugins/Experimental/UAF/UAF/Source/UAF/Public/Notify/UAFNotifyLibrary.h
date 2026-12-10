// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Templates/Function.h"
#include "Templates/SubclassOf.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "Variables/UAFInputVariableReference.h"

#include "UAFNotifyLibrary.generated.h"

#define UE_API UAF_API

class FProperty;
class UAnimNotifyState;
class UAnimSequenceBase;
struct FBindableValueBase;

namespace UE::UAF::Notify
{
	// Called for each bindable UPROPERTY found on a notify instance. Return false to stop the walk.
	using FNotifyBindableVisitor = TFunctionRef<bool(const FBindableValueBase& InBindable, const FProperty& InProperty)>;

	// Visits every FBindableValueBase-derived UPROPERTY on InNotify, recursing through nested structs,
	// containers and instanced structs. Object references are not followed, so the notify's handler and
	// any other referenced objects are never inspected.
	UE_API void ForEachBindable(const UObject& InNotify, FNotifyBindableVisitor InVisitor);

	// True if any bindable on InNotify reads InVariableName, either directly or through a sub-property
	// path into it. Function bindings and constants never match. Matches by name only; the owning asset
	// of the bound variable is not checked.
	UE_API bool IsBoundToVariable(const UObject& InNotify, FName InVariableName);
}

/** A notify-state span authored on an animation, in asset-local seconds. */
USTRUCT(BlueprintType)
struct FUAFNotifyWindow
{
	GENERATED_BODY()

	// The per-track notify-state instance authored on the animation.
	UPROPERTY(BlueprintReadOnly, Category="Notify")
	TObjectPtr<UAnimNotifyState> NotifyState = nullptr;

	// Authored start of the span, excluding trigger offsets.
	UPROPERTY(BlueprintReadOnly, Category="Notify")
	float StartTime = 0.f;

	// Authored end of the span (start plus duration), excluding trigger offsets.
	UPROPERTY(BlueprintReadOnly, Category="Notify")
	float EndTime = 0.f;
};

/** Blueprint queries over the UAF notifies authored on an animation. */
UCLASS(MinimalAPI)
class UUAFNotifyLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Find the notify-state spans on Animation whose notify reads TargetVariable through any of its bindable
	 * properties, e.g. the target transform of a warp notify bound to an Input variable.
	 *
	 * Matches by variable name only (the owning asset is not checked), and matches both direct variable bindings
	 * and sub-property paths into the variable. Constant values and function bindings never match.
	 * NotifyClass, when set, restricts results to notifies of that class or a subclass.
	 * Only notifies authored on Animation itself are visited; segments of composites and montages are not traversed.
	 * Times are the authored span (start through start plus duration) without trigger offsets, matching the span a
	 * UAF modifier notify runs for. Results keep the animation's notify order. OutWindows is cleared on every call.
	 */
	UFUNCTION(BlueprintCallable, Category="Animation|UAF|Notify", meta=(DisplayName="Get UAF Notify Windows Bound to Variable", AutoCreateRefTerm="TargetVariable"))
	static UE_API void GetNotifyWindowsBoundToVariable(const UAnimSequenceBase* Animation, const FUAFInputVariableReference& TargetVariable, TSubclassOf<UAnimNotifyState> NotifyClass, TArray<FUAFNotifyWindow>& OutWindows);

	/**
	 * True if any bindable property on Notify (a notify or notify-state instance) reads VariableName, either directly
	 * or through a sub-property path into it. Constant values and function bindings never match.
	 */
	UFUNCTION(BlueprintPure, Category="Animation|UAF|Notify", meta=(DisplayName="Is UAF Notify Bound to Variable"))
	static UE_API bool IsNotifyBoundToVariable(const UObject* Notify, FName VariableName);
};

#undef UE_API
