// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commandlets/Commandlet.h"
#include "StateTreeCompileAllCommandlet.generated.h"

class ISourceControlProvider;

class UStateTree;

/**
 * Commandlet to recompile all StateTree assets in the project
 */
UCLASS()
class UStateTreeCompileAllCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UStateTreeCompileAllCommandlet(const FObjectInitializer& ObjectInitializer);

	//~ Begin UCommandlet Interface
	virtual int32 Main(const FString& Params) override;
	//~ End UCommandlet Interface

protected:
	bool CompileAndSaveStateTree(TNonNullPtr<UStateTree> StateTree) const;

	ISourceControlProvider* SourceControlProvider = nullptr;
};


