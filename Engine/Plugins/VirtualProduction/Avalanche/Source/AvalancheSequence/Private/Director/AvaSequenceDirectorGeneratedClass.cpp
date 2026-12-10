// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Director/AvaSequenceDirectorGeneratedClass.h"
#include "AvaSequence.h"
#include "Director/AvaSequenceDirector.h"

void UAvaSequenceDirectorGeneratedClass::UpdateProperties(UAvaSequenceDirector* InDirector)
{
	if (!InDirector)
	{
		return;
	}

	TMap<FName, FSoftObjectProperty*> PropertyMap;

	for (FSoftObjectProperty* Property : TFieldRange<FSoftObjectProperty>(this))
	{
		check(Property);

		ensureMsgf(!PropertyMap.Contains(Property->GetFName())
			, TEXT("There are properties with the same name: '%s'"), *Property->GetName());

		PropertyMap.Add(Property->GetFName(), Property);
	}

	for (const FAvaSequenceInfo& Info : SequenceInfos)
	{
		// Find property with the same name as the sequence and assign the sequence to it.
		if (FSoftObjectProperty* const* Property = PropertyMap.Find(Info.SequenceName))
		{
			check(*Property);
			(*Property)->SetObjectPropertyValue_InContainer(InDirector, Info.Sequence.Get());
		}
	}
}
