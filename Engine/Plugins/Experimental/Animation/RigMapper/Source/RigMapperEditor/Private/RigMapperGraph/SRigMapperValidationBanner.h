// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "RigMapperDefinition.h"

enum class ERigMapperValidationBannerState : uint8
{
	Hidden,
	Success,
	Warning,
	Error,
	/** Graph holds changes that have not been applied to the definition; sticky until the next save. */
	Unapplied
};

class SRigMapperValidationBanner : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRigMapperValidationBanner) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetValidationResult(const FRigMapperValidationContext& InContext);
	void Clear();

	/** Shows the "unsaved changes" state. Ignores Dismiss - only a save (which applies the graph) clears it. */
	void SetUnapplied();

	/** Clears the banner only if it currently shows the unapplied state; validation results are left alone. */
	void ClearUnapplied();

private:
	EVisibility GetBannerVisibility() const;
	FSlateColor GetBannerColor() const;
	const FSlateBrush* GetStatusIcon() const;
	FText GetSummaryText() const;
	FText GetDetailText() const;
	EVisibility GetDetailVisibility() const;
	EVisibility GetShowLogVisibility() const;

	FReply OnDismissClicked();
	FReply OnShowLogClicked();
	FReply OnToggleDetailClicked();
	EVisibility GetDismissVisibility() const;

	/** Validation state, driven by explicit Validate / save. */
	ERigMapperValidationBannerState State = ERigMapperValidationBannerState::Hidden;
	FRigMapperValidationContext CachedContext;
	bool bDetailExpanded = false;

	/**
	 * Unapplied is tracked independently of validation: a manual Validate must not hide the fact that
	 * the graph is still ahead of the definition. Unapplied wins the display until a save clears it.
	 */
	bool bUnapplied = false;

	ERigMapperValidationBannerState GetEffectiveState() const
	{
		return bUnapplied ? ERigMapperValidationBannerState::Unapplied : State;
	}
};
