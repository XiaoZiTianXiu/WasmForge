// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ScriptTestActor.h"

//////////////////////////////////////////////////////////////////////////

AScriptTestActor::AScriptTestActor(const FObjectInitializer& ObjectInitializer)
	: Super( ObjectInitializer )
{
}

float AScriptTestActor::TestFunction(float InValue, float InFactor, bool bMultiply)
{
	if (bMultiply)
	{
		return InValue * InFactor;
	}
	else
	{
		return InValue / InFactor;
	}
}