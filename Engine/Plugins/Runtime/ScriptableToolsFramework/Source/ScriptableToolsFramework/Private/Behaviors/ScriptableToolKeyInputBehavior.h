// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Behaviors/ScriptableToolBehaviorDelegates.h"
#include "ScriptableToolBehavior.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"

#include "ScriptableToolKeyInputBehavior.generated.h"

class UScriptableModularBehaviorTool;
class UKeyInputBehavior;

UCLASS()
class UScriptableToolKeyInputBehavior : public UScriptableToolBehavior, public IKeyInputBehaviorTarget
{
	GENERATED_BODY()

public:
	UScriptableToolKeyInputBehavior() {};

	void Init(TObjectPtr<UScriptableModularBehaviorTool> BehaviorHostIn,
		FMouseBehaviorModiferCheckDelegate ModifierCheckFuncIn,
		FOnKeyStateToggleDelegate OnKeyPressedFuncIn,
		FOnKeyStateToggleDelegate OnKeyReleasedFuncIn,
		FOnForceEndCaptureDelegate_ScriptableTools OnForceEndCaptureFuncIn,
		const TArray<FKey>& ListenKeysIn,
		bool bRequireAllKeys);

	virtual UKeyInputBehavior* CreateNewBehavior() const;
	virtual UInputBehavior* GetWrappedBehavior() override;

	virtual void OnKeyPressed(const FKey& KeyID) override;
	virtual void OnKeyReleased(const FKey& KeyID) override;
	virtual void OnForceEndCapture() override;

	virtual void OnUpdateModifierState(int ModifierID, bool bIsOn) override;

private:

	UPROPERTY()
	TObjectPtr<UScriptableModularBehaviorTool> BehaviorHost;

	UPROPERTY()
	TObjectPtr<UKeyInputBehavior> Behavior;

	UPROPERTY()
	FMouseBehaviorModiferCheckDelegate ModifierCheckFunc;

	UPROPERTY()
	FOnKeyStateToggleDelegate	OnKeyPressedFunc;

	UPROPERTY()
	FOnKeyStateToggleDelegate OnKeyReleasedFunc;

	UPROPERTY()
	FOnForceEndCaptureDelegate_ScriptableTools OnForceEndCaptureFunc;

	UPROPERTY()
	TArray<FKey> ListenKeys;
};
