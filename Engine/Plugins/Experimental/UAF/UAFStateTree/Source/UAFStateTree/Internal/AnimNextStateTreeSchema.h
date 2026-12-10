// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StateTreeSchema.h"

#include "AnimNextStateTreeSchema.generated.h"


UCLASS(HideDropDown)
class UAFSTATETREE_API UStateTreeAnimNextSchema : public UStateTreeSchema
{
	GENERATED_BODY()
public:
	UStateTreeAnimNextSchema();
	
	static const FName AnimStateTreeExecutionContextName;

	virtual bool IsStructAllowed(const UScriptStruct* InScriptStruct) const override;
	virtual bool IsClassAllowed(const UClass* InScriptStruct) const override;
	virtual bool IsExternalItemAllowed(const UStruct& InStruct) const override;
	
	virtual TConstArrayView<FStateTreeExternalDataDesc> GetContextDataDescs() const override { return ContextDataDescs; }
	virtual EStateTreeParameterDataType GetGlobalParameterDataType() const override;
	
#if WITH_EDITOR
	virtual bool AllowUtilityConsiderations() const override { return false; }
	virtual bool AllowEvaluators() const override { return false; }
	virtual bool AllowQueuedCompilation() const override { return false; }
#endif // WITH_EDITOR
protected:
	/** List of named external data required by schema and provided to the state tree through the execution context. */
	UPROPERTY()
	TArray<FStateTreeExternalDataDesc> ContextDataDescs;
};
