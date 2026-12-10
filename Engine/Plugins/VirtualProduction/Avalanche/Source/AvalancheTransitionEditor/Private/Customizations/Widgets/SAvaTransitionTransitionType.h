// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Widgets/SCompoundWidget.h"

class IPropertyHandle;
class IPropertyHandleArray;
enum class ECheckBoxState : uint8;
enum class EStateTreeTransitionType : uint8;

class SAvaTransitionTransitionType : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaTransitionTransitionType) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedPtr<IPropertyHandleArray>& InTransitionsHandle);

protected:
	//~ Begin SWidget
	virtual void Tick(const FGeometry& InAllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	//~ End SWidget

private:
	void UpdateTransition();

	ECheckBoxState GetTransitionCheckState(EStateTreeTransitionType InTransitionType) const;

	void SetTransitionType(ECheckBoxState InCheckState, EStateTreeTransitionType InTransitionType);

	TSharedPtr<IPropertyHandleArray> TransitionArrayHandle;

	TSharedPtr<IPropertyHandle> TransitionHandle;

	TOptional<EStateTreeTransitionType> TransitionType;
};
