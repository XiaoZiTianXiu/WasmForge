// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimationRuntime.h"
#include "AnimNextExecuteContext.h"
#include "ChooserPlayerTraitData.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"

#include "AnimNodeResult.generated.h"

namespace UE::UAF::Chooser
{

struct FUAFChooserPlayerNodeDesc;


USTRUCT()
struct FAnimNodeResult : public FObjectChooserBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "NodeData", meta = (ExcludeBaseStruct))
	FUAFAnimNodeDescEx NodeData;

	// FObjectChooserBase interface
	virtual UObject* ChooseObject(FChooserEvaluationContext& Context) const final override;
	virtual EIteratorStatus IterateObjects(FChooserEvaluationContext& Context, FObjectChooserIteratorCallback Callback) const final override;

#if WITH_EDITOR
	virtual UObject* GetReferencedObject() const override
	{
		if (NodeData.IsValid())
		{
			if (const IUAFAnimNodeDescHasAsset* HasAsset = NodeData.Get()->FindInterface<IUAFAnimNodeDescHasAsset>())
			{
				return HasAsset->GetAsset();
			}
		}
		return nullptr;
	}
#endif
};

}
