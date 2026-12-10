// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EaseCurveTool.h"
#include "Templates/SharedPointer.h"
#include "EaseCurveToolMenuContext.generated.h"

class UToolMenu;

UCLASS()
class UEaseCurveToolMenuContext : public UObject
{
	GENERATED_BODY()

public:
	void Init(const TWeakPtr<UE::EaseCurveTool::FEaseCurveTool>& InWeakTool)
	{
		WeakTool = InWeakTool;
	}

	TSharedPtr<UE::EaseCurveTool::FEaseCurveTool> GetTool() const
	{
		return WeakTool.Pin();
	}

	DECLARE_DELEGATE_OneParam(FOnPopulateMenu, UToolMenu*);
	FOnPopulateMenu OnPopulateMenu;

protected:
	TWeakPtr<UE::EaseCurveTool::FEaseCurveTool> WeakTool;
};
