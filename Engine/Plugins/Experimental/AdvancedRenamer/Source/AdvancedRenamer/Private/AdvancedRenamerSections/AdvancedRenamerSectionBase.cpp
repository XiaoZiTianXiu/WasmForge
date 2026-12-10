// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AdvancedRenamerSectionBase.h"

#include "IAdvancedRenamer.h"

void FAdvancedRenamerSectionBase::Init(TSharedRef<IAdvancedRenamer> InRenamer)
{
	RenamerWeakPtr = InRenamer;
	ResetToDefault();
}

FAdvancedRenamerExecuteSection FAdvancedRenamerSectionBase::GetSection() const
{
	return Section;
}

void FAdvancedRenamerSectionBase::MarkRenamerDirty() const
{
	if (const TSharedPtr<IAdvancedRenamer>& Renamer = RenamerWeakPtr.Pin())
	{
		Renamer->MarkDirty();
	}
}
