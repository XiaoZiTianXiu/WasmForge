// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Layout/Visibility.h"
#include "Input/Reply.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "SlateFwd.h"
#include "Styling/SlateTypes.h"

class SLoreSourceControlSettings : public SCompoundWidget
{
public:
	
	SLATE_BEGIN_ARGS(SLoreSourceControlSettings) {}
	
	SLATE_END_ARGS()

public:

	void Construct(const FArguments& InArgs);

private:

	EVisibility GetAutoCheckOutVisibility() const;
	bool IsAutoCheckOutTogglable() const;
	ECheckBoxState IsAutoCheckOutChecked() const;
	void OnAutoCheckOutChanged(ECheckBoxState InValue);
	void OnAutoCheckOutChanged(bool bEnabled);
	FText GetAutoCheckOutCheckBoxToolTipText() const;
	static FText GetAutoCheckOutDescription();

	bool IsAutoUndoTogglable() const;
	ECheckBoxState IsAutoUndoChecked() const;
	void OnAutoUndoChanged(ECheckBoxState InValue);
	void OnAutoUndoChanged(bool bEnabled);
	FText GetAutoUndoCheckBoxToolTipText() const;
	static FText GetAutoUndoDescription();

	bool IsAutoBackupTogglable() const;
	ECheckBoxState IsAutoBackupChecked() const;
	void OnAutoBackupChanged(ECheckBoxState InValue);
	void OnAutoBackupChanged(bool bEnabled);
	FText GetAutoBackupCheckBoxToolTipText() const;
	static FText GetAutoBackupDescription();

	bool IsAutoBackupOnExternalSaveTogglable() const;
	ECheckBoxState IsAutoBackupOnExternalSaveChecked() const;
	void OnAutoBackupOnExternalSaveChanged(ECheckBoxState InValue);
	void OnAutoBackupOnExternalSaveChanged(bool bEnabled);
	FText GetAutoBackupOnExternalSaveCheckBoxToolTipText() const;
	static FText GetAutoBackupOnExternalSaveDescription();

#if !UE_BUILD_SHIPPING
	static FText GetBackendServerOverrideDescription();
#endif

	bool IsRewound() const;
};
