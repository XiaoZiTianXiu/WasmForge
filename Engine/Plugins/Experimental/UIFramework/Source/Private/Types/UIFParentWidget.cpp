// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Types/UIFParentWidget.h"
#include "UIFWidget.h"
#include "UIFPlayerComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UIFParentWidget)

/**
 *
 */
FUIFrameworkParentWidget::FUIFrameworkParentWidget(UUIFrameworkWidget* InWidget)
	: Parent(InWidget)
	, bIsParentAWidget(true)
{
}


FUIFrameworkParentWidget::FUIFrameworkParentWidget(UUIFrameworkPlayerComponent* InPlayer)
	: Parent(InPlayer)
	, bIsParentAWidget(false)
{
}


UUIFrameworkWidget* FUIFrameworkParentWidget::AsWidget() const
{
	return CastChecked<UUIFrameworkWidget>(Parent);
}


UUIFrameworkPlayerComponent* FUIFrameworkParentWidget::AsPlayerComponent() const
{
	return CastChecked<UUIFrameworkPlayerComponent>(Parent);
}

bool FUIFrameworkParentWidget::operator== (const UUIFrameworkWidget* Other) const
{
	return Other == Parent && bIsParentAWidget;
}
