// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::UAF::Editor
{

/**
 * Captures mouse-wheel events on its child content and fires simple delegates. 
 * Slate doesn't expose mouse wheel events, so a wrapper widget is the cleanest way to do this.
 */
class SMouseWheelHandler : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMouseWheelHandler) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	/** Called when wheel delta > 0. */
	FSimpleDelegate OnScrollUp;

	/** Called when wheel delta < 0. */
	FSimpleDelegate OnScrollDown;

	void Construct(const FArguments& InArgs);

	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
};

} // namespace UE::UAF::Editor
