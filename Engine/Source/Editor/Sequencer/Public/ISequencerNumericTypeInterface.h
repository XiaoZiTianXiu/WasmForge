// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/Input/NumericTypeInterface.h"

class IPropertyHandle;
class ISequencer;

namespace UE::Sequencer
{

enum class ENumericIntent
{
	Position,
	Duration
};

struct FSequencerNumericTypeInterface
{
	TSharedRef<INumericTypeInterface<double>> Interface;
	ENumericIntent Intent;

	FSequencerNumericTypeInterface(TSharedRef<INumericTypeInterface<double>> InInterface, ENumericIntent InIntent = ENumericIntent::Position)
		: Interface(InInterface)
		, Intent(InIntent)
	{}

	virtual ~FSequencerNumericTypeInterface() = default;

	SEQUENCER_API virtual int32 GetRelevancyScore(const ISequencer& Sequencer, TSharedPtr<IPropertyHandle> Property) const;
};

} // namespace UE::Sequencer
