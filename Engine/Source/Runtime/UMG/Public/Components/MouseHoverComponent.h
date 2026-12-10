// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Extensions/UIComponent.h"
#include "UObject/ObjectMacros.h"

#include "MouseHoverComponent.generated.h"

/** This is a class for a Component that exposes the mouse hover state of its Owner widget. */
UCLASS(MinimalAPI)
class UMouseHoverComponent : public UUIComponent
{
	GENERATED_BODY()

public:

	bool GetIsHovered() const { return bIsHovered; }

	void OnMouseHoverChanged(bool InbIsHovered);

private:

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Getter = "GetIsHovered", FieldNotify, Category = "Mouse Hover State", meta = (AllowPrivateAccess))
	bool bIsHovered = false;

	virtual TSharedRef<SWidget> RebuildWidgetWithContent(const TSharedRef<SWidget> OwnerContent) override;
};