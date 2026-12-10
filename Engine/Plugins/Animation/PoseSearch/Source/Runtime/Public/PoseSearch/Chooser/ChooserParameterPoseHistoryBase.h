// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include <IHasContext.h>

#include "CoreMinimal.h"
#include "IChooserParameterBase.h"
#include "PoseSearch/PoseSearchHistory.h"
#include "ChooserParameterPoseHistoryBase.generated.h"

USTRUCT()
struct FChooserParameterPoseHistoryBase : public FChooserParameterBase
{
	GENERATED_BODY()
	virtual bool GetValue(FChooserEvaluationContext& Context, FPoseHistoryReference& OutResult) const { return false; }
	virtual bool GetValue(FChooserEvaluationContext& Context, FPoseSearchHistory& OutResult) const { return false; }
	virtual bool IsBound() const { return false; }
};