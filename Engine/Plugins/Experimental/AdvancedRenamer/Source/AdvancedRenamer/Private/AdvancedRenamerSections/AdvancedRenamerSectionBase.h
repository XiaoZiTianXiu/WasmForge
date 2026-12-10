// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAdvancedRenamerSection.h"

/**
 * Base class for all the default sections, implementing common behavior for them
 */
class FAdvancedRenamerSectionBase : public IAdvancedRenamerSection
{
public:
	/** Init the given section */
	virtual void Init(TSharedRef<IAdvancedRenamer> InRenamer) override;

	/** Return the section information*/
	virtual FAdvancedRenamerExecuteSection GetSection() const override;

protected:
	/** Mark the Renamer dirty, this will make the Renamer re-execute the Rename logic */
	virtual void MarkRenamerDirty() const override;

protected:
	/** Section information of this extension */
	FAdvancedRenamerExecuteSection Section;
	
	/** Weak pointer to the Renamer */
	TWeakPtr<IAdvancedRenamer> RenamerWeakPtr;
};
