// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Variables/K2Node_UAFComponentGetVariable.h"

#include "K2Node_UAFComponentGetOutputVariable.generated.h"

// Reads the last completed evaluation of an Output variable through the UAF component.
UCLASS(MinimalAPI)
class UK2Node_UAFComponentGetOutputVariable : public UK2Node_UAFComponentGetVariable
{
	GENERATED_BODY()

public:
	UAFUNCOOKEDONLY_API UK2Node_UAFComponentGetOutputVariable();

private:
	//~ Begin UK2Node_UAFComponentGetVariable Interface
	virtual bool UpgradeLegacyVariablePin() override;
	virtual void ValidateVariableScope(const FAnimNextVariableReference& InVariable, FCompilerResultsLog& MessageLog) const override;
	//~ End UK2Node_UAFComponentGetVariable Interface
};
