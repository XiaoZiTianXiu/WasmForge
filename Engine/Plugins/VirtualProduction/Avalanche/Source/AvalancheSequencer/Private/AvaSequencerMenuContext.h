// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "AvaSequencerMenuContext.generated.h"

class FAvaSequencer;

UCLASS()
class UAvaSequencerMenuContext : public UObject
{
	GENERATED_BODY()

public:
	TSharedPtr<FAvaSequencer> GetAvaSequencer() const
	{
		return AvaSequencerWeak.Pin();
	}

	void SetAvaSequencer(const TWeakPtr<FAvaSequencer>& InAvaSequencerWeak)
	{
		AvaSequencerWeak = InAvaSequencerWeak;
	}

private:
	TWeakPtr<FAvaSequencer> AvaSequencerWeak;
};
