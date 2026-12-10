// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "FieldNotificationId.h"
#include "SGraphPin.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class SWidget;
class UEdGraphPin;

namespace UE::FieldNotification
{

class SFieldNotificationGraphPin : public SGraphPin
{
public:
	DECLARE_DELEGATE_OneParam(FFieldNotificationGraphPinSetValue, FFieldNotificationId);

	SLATE_BEGIN_ARGS(SFieldNotificationGraphPin){}
		SLATE_EVENT(FFieldNotificationGraphPinSetValue, OnSetValue)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj);

	//~ Begin SGraphPin Interface
	virtual TSharedRef<SWidget>	GetDefaultValueWidget() override;
	//~ End SGraphPin Interface

private:
	FFieldNotificationId GetValue() const;
	void SetValue(FFieldNotificationId NewValue);

private:
	FFieldNotificationGraphPinSetValue OnSetValue;
};

} //namesapce