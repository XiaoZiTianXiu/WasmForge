// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::ConcertInsightsClient
{
	/** Extends the editor status bar with the Multi-User widget. */
	void ExtendEditorStatusBarWithMultiUserWidget();
	
	class SMultiUserStatusBar : public SCompoundWidget
	{
	public:

		/** Register the UToolMenu for the combo button. */
		static void RegisterMultiUserToolMenu();

		SLATE_BEGIN_ARGS(SMultiUserStatusBar) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs);

	private:
		TSharedRef<SWidget> MakeComboButton();
		TSharedRef<SWidget> MakeSessionConnectionIndicator() const;
		
		TSharedRef<SWidget> MakeTraceMenu() const;

		static bool IsConnectedToSession();
		static FText GetConnectionTooltip();
		static FText GetCurrentSessionLabel();
	};
}

