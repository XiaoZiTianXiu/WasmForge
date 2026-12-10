// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SRigSpacePicker.h"

namespace UE::ControlRigEditor
{
	/** Wraps SRigSpacePicker to be suitable as a dialog */	
	class SRigSpacePickerDialog
		: public SRigSpacePicker
	{
	public:
		/** Constructs this widget */
		void Construct(const FArguments& InArgs, const TSharedRef<FRigSpacePickerModelBase>& InModel);

		/** Shows this widget as a dialog */
		TSharedPtr<SWindow> OpenDialog(bool bModal = true);

		/** Closes the dialog */
		void CloseDialog();

	protected:
		//~ Begin SWidget interface
		virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
		virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
		virtual bool SupportsKeyboardFocus() const override;
		//~ End SWidget interface

		//~ Begin SRigSpacePicker interface
		virtual void OnItemSelected(TSharedPtr<FRigSpacePickerItem> Item, ESelectInfo::Type SelectInfo) override;
		virtual void OnIsAddMenuOpenChanged(const bool bIsOpen) override;
		//~ End SRigSpacePicker interface

	private:
		/** Called when the window was deactivated */
		void OnWindowDeactivated();

		/** Destroys the dialog window, handing the keyboard focus back to the widget that had it before the dialog opened if requested */
		void CloseDialogWindow(bool bRestoreFocus);

		/** The dialog window if currently displayed as dialog */
		TWeakPtr<SWindow> WeakDialogWindow;

		/** The widget we want to pass keyboard focus to when this widget is displayed as a dialog */
		TWeakPtr<SWidget> WeakWidgetToFocusOnDialogClosed;

		/** True when the add menu is open */
		bool bIsAddMenuOpen = false;

		/** True once the dialog window has been activated, from then on losing the activation means the user dismissed the dialog */
		bool bWasDialogWindowActivated = false;

		/** Time at which the add menu was closed the last time */
		double AddMenuCloseTime = 0.0;
	};
}
