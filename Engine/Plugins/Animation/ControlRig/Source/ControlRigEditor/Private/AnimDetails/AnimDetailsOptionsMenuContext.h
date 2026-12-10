// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimDetailsOptionsMenuContext.generated.h"

namespace UE::ControlRigEditor { class SAnimDetailsOptions; }

/** Menu context for the anim details options menu */
UCLASS()
class UAnimDetailsOptionsMenuContext
	: public UObject
{
	GENERATED_BODY()

public:
	/** The anim details options widget that uses this menu context */
	TWeakPtr<UE::ControlRigEditor::SAnimDetailsOptions> WeakAnimDetailsOptions;
};
