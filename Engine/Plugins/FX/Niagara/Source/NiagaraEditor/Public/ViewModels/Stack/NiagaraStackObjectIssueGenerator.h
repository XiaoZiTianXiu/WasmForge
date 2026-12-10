// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ViewModels/Stack/NiagaraStackObject.h"

struct FNiagaraPlatformSet;

class INiagaraStackObjectIssueGenerator
{
public:
	virtual ~INiagaraStackObjectIssueGenerator()= default;
	virtual void GenerateIssues(void* Object, UNiagaraStackObject* StackObject, TArray<UNiagaraStackEntry::FStackIssue>& NewIssues) = 0;
};

class FNiagaraPlatformSetIssueGenerator : public INiagaraStackObjectIssueGenerator
{
public:
	virtual void GenerateIssues(void* Object, UNiagaraStackObject* StackObject, TArray<UNiagaraStackEntry::FStackIssue>& NewIssues)override;
private:
	static void FixIssue(FNiagaraPlatformSet* PlatformSet, TWeakObjectPtr<UObject> WeakObject, FName CVarName);
};
