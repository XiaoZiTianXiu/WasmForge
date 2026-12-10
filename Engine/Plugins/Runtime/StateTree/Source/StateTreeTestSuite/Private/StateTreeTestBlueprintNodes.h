// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Blueprint/StateTreeConditionBlueprintBase.h"
#include "Blueprint/StateTreeConsiderationBlueprintBase.h"
#include "Blueprint/StateTreeEvaluatorBlueprintBase.h"
#include "Blueprint/StateTreeTaskBlueprintBase.h"
#include "Engine/Blueprint.h"
#include "Factories/BlueprintFactory.h"
#include "Misc/FeedbackContext.h"
#include "UObject/Package.h"

namespace UE::StateTree::Tests::Private
{
	/** Blueprint node classes created the way a user authors them, in the transient package. */
	struct FBlueprintNodeClasses
	{
		UClass* Task = nullptr;
		UClass* OtherTask = nullptr;
		UClass* Condition = nullptr;
		UClass* Consideration = nullptr;
		UClass* Evaluator = nullptr;
	};

	inline UClass* MakeBlueprintNodeClass(UClass* ParentClass)
	{
		UBlueprintFactory* Factory = NewObject<UBlueprintFactory>();
		Factory->ParentClass = ParentClass;
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), FName("BP_StateTreeTestNode"));
		const UBlueprint* Blueprint = Cast<UBlueprint>(Factory->FactoryCreateNew(UBlueprint::StaticClass(), GetTransientPackage(), Name, RF_Transient, nullptr, GWarn));
		return Blueprint ? Blueprint->GeneratedClass.Get() : nullptr;
	}

	inline FBlueprintNodeClasses MakeBlueprintNodeClasses()
	{
		FBlueprintNodeClasses Classes;
		Classes.Task = MakeBlueprintNodeClass(UStateTreeTaskBlueprintBase::StaticClass());
		Classes.OtherTask = MakeBlueprintNodeClass(UStateTreeTaskBlueprintBase::StaticClass());
		Classes.Condition = MakeBlueprintNodeClass(UStateTreeConditionBlueprintBase::StaticClass());
		Classes.Consideration = MakeBlueprintNodeClass(UStateTreeConsiderationBlueprintBase::StaticClass());
		Classes.Evaluator = MakeBlueprintNodeClass(UStateTreeEvaluatorBlueprintBase::StaticClass());
		return Classes;
	}
}
