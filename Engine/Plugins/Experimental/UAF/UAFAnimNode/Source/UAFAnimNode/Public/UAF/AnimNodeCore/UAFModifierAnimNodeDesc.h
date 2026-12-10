// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"

#include "UAFModifierAnimNodeDesc.generated.h"

namespace UE::UAF
{
	/**
	 * FUAFModifierAnimNodeDesc
	 *
	 * Base struct for modifier anim node shared data description. Modifiers have a single input that they wrap.
	 * Allows for special handling in details panel visualization.
	 */
	USTRUCT(meta=(Hidden))
	struct FUAFModifierAnimNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY(EditAnywhere, Category = Properties, meta = (ExcludeBaseStruct, EditCondition = "bShowChildren", EditConditionHides, HideEditConditionToggle))
		TInstancedStruct<FUAFAnimNodeDesc> Input;

		// FUAFAnimNodeDesc impl
		[[nodiscard]] virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack) override;
		
	private:
#if WITH_EDITORONLY_DATA
		// This flag is used to hide child nodes within the editor details panel under certain authoring scenarios
		UPROPERTY()
		bool bShowChildren = true;

		friend struct FUAFAnimNodeDescEx;
#endif
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline void* FUAFModifierAnimNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
	{
		// A modifier implements nothing of its own here. It wraps Input, so a search continues there
		if (Input.IsValid())
		{
			VisitorStack.Add(&Input.GetMutable());
		}

		return nullptr;
	}
}
