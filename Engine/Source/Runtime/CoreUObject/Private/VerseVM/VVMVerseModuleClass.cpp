// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VerseVM/VVMVerseModuleClass.h"

#include "VerseVM/VVMEngineEnvironment.h"
#include "VerseVM/VVMPersistence.h"
#include "VerseVM/VVMVerse.h"

void UVerseModuleClass::PostLoad()
{
	Super::PostLoad();

	if (bHasPersistentMaps)
	{
		if (Verse::IEngineEnvironment* Environment = Verse::VerseVM::GetEngineEnvironment())
		{
			Environment->GetPersistence()->OnPersistentMapsPairable().Broadcast();
		}
	}
}
