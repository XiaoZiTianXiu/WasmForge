// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "CompositeCommand.h"


#include "EditorUtilityBlueprint.h"
#include "EngineUtils.h"
#include "UserToolBoxBaseBlueprint.h"
#include "UTBBaseTab.h"
#include "Engine/Selection.h"
#include "UserToolBoxBasicCommand.h"

void UCompositeCommand::Execute()
{

	for (UUTBBaseCommand* Command:Commands)
	{
		
		
		if (!IsValid(Command))
		{
			continue;	
		}
		Command->ExecuteCommand();
	}
}

