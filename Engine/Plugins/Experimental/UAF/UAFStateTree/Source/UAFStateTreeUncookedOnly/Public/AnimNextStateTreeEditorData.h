// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextStateTree.h"
#include "StateTreeEditorData.h"
#include "UncookedOnlyUtils.h"

#include "AnimNextStateTreeEditorData.generated.h"

enum class EAnimNextEditorDataNotifType : uint8;

UCLASS()
class UAFSTATETREEUNCOOKEDONLY_API UAnimNextStateTreeTreeEditorData : public UStateTreeEditorData
{
	GENERATED_BODY()

public:
	//~ Begin UStateTreeEditorData overrides
	virtual void PostLoad() override;
	virtual const FInstancedPropertyBag& GetRootParametersPropertyBag() const override;
	virtual void CreateRootProperties(TArrayView<UE::PropertyBinding::FPropertyCreationDescriptor> InOutCreationDescs) override;
	//~ End UStateTreeEditorData overrides

protected:
	void HandleStateTreeAssetChanges(UUAFRigVMAssetEditorData* InEditorData, EAnimNextEditorDataNotifType InType, UObject* InSubject) const;

	friend class UAnimNextStateTree_EditorData;
};