// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/AnimNextAnimationGraph.h"
#include "AnimNodes/UAFLayerStackAnimNode.h"

#include "UAFLayerStack.generated.h"

UCLASS(BlueprintType, MinimalAPI)
class UUAFLayerStack : public UUAFAnimGraph
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UAF")
	UE::UAF::Layering::FUAFLayerConfig AnimNodeLayerConfig;
	
	friend class UUAFLayerStack_EditorData;
	friend class UUAFLayerStackFactory;
	
#if WITH_EDITOR
public:
	void IncrementCompileCounter()
	{
		CompileCounter++;	
	}
	
	int32 GetCompileCounter()
	{
		return CompileCounter;
	}
private:
	int32 CompileCounter = 0;
#endif
};
