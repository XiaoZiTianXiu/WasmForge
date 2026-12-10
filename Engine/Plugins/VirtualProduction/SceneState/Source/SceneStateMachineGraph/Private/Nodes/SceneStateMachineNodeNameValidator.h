// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "Kismet2/Kismet2NameValidators.h"
#include "UObject/NameTypes.h"

class USceneStateMachineNode;

namespace UE::SceneState::Graph
{

class FStateMachineNodeNameValidator : public INameValidatorInterface
{
public:
	explicit FStateMachineNodeNameValidator(const USceneStateMachineNode* InNodeToValidate);

private:
	//~ Begin INameValidatorInterface
	virtual EValidatorResult IsValid(const FName& InName, bool bInOriginal) override;
	virtual EValidatorResult IsValid(const FString& InName, bool bInOriginal) override;
	//~ End INameValidatorInterface

	TSet<FName> Names;
};

} // UE::SceneState::Graph
