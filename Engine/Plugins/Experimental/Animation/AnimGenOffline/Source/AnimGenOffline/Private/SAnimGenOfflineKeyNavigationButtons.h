// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVM/Views/SKeyNavigationButtons.h"

namespace UE::AnimGenOffline
{
	/** Generator channel buttons keep time navigation available when key insertion is disabled. */
	class SAnimGenOfflineKeyNavigationButtons : public UE::Sequencer::SKeyNavigationButtons
	{
	public:
		using FArguments = UE::Sequencer::SKeyNavigationButtons::FArguments;

		/** Builds the requested buttons and evaluates key insertion availability from live channel state. */
		void Construct(const FArguments& InArgs, const TSharedPtr<UE::Sequencer::FViewModel>& InModel,
			TAttribute<bool> InCanAddKey);

		/** Reports whether the key insertion button is enabled without disabling time navigation. */
		bool IsAddKeyEnabled() const;

		/** Executes key insertion only while the live channel permits it. */
		FReply OnAddKeyClicked();

	private:
		TAttribute<bool> CanAddKeyAttribute;
	};
}
