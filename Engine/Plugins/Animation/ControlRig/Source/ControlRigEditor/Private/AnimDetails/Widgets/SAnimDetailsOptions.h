// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Widgets/SCompoundWidget.h"

class UToolMenu;

namespace UE::ControlRigEditor
{
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnAnimDetailsOptionChanged, const FName /*InPropertyName*/);

	/** The options menu for anim details */
	class SAnimDetailsOptions
		: public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAnimDetailsOptions)
			{}

			/** Event raised when options changed */
			SLATE_EVENT(FSimpleDelegate, OnOptionsChanged)

		SLATE_END_ARGS()

		/** Constructs this widget */
		void Construct(const FArguments& InArgs);

		/** Returns a delegate broadcast with the property name when a setting changed */
		static FOnAnimDetailsOptionChanged& OnChanged();

	private:
		/** Creates the options menu */
		TSharedRef<SWidget> MakeOptionsMenu();

		/** Populates the menu */
		static void PopulateMenu(UToolMenu* InMenu);

		/** Returns true if the expand transform properties option is enabled */
		bool IsExpandTransformPropertiesChecked() const;

		/** Toggles the expand transform properties option */
		void ToggleExpandTransformProperties();

		/** Returns the value for the num fractional digits option */
		uint8 GetNumFractionalDigits() const;

		/** Called when num fractional digits changed */
		void OnNumFractionalDigitsChanged(const uint8 InNumFractionalDigits);

		/** Called when num fractional digits were committed */
		void OnNumFractionalDigitsCommitted(const uint8 InNumFractionalDigits, const ETextCommit::Type InTextCommit);

		/** Returns true if the LMB selects range option is enabled */
		bool IsLMBSelectsRangeChecked() const;

		/** Toggles the LMB selects range option */
		void ToggleLMBSelectsRange();

		/** Returns true if the sync timeline display option is enabled */
		bool IsSyncTimelineDisplayChecked() const;

		/** Toggles the sync timeline display option */
		void ToggleSyncTimelineDisplay();

		/** Delegate executed when options changed */
		FSimpleDelegate OnOptionsChangedDelegate;
	};
}
