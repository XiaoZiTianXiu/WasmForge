// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/K2Node_UAFComponentGetOutputVariable.h"

#include "Component/AnimNextComponent.h"
#include "KismetCompiler.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextVariableReference.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(K2Node_UAFComponentGetOutputVariable)

UK2Node_UAFComponentGetOutputVariable::UK2Node_UAFComponentGetOutputVariable()
{
	FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(UUAFComponent, BlueprintGetOutputVariableReference), UUAFComponent::StaticClass());
}

bool UK2Node_UAFComponentGetOutputVariable::UpgradeLegacyVariablePin()
{
	// Output pins were typed from the start.
	return false;
}

void UK2Node_UAFComponentGetOutputVariable::ValidateVariableScope(const FAnimNextVariableReference& InVariable, FCompilerResultsLog& MessageLog) const
{
	if (!UE::UAF::UncookedOnly::FUtils::IsOutputScopeVariable(InVariable))
	{
		MessageLog.Error(*FString::Printf(TEXT("@@ variable '%s' is not Output scope. Get Output Variable requires an Output declaration."), *InVariable.GetName().ToString()), this);
	}
}
