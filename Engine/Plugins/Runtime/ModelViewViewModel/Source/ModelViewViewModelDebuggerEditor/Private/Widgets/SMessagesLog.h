// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"


namespace UE::MVVM
{

class SMessagesLog : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMessagesLog) { }
	SLATE_END_ARGS()

public:
	void Construct(const FArguments& InArgs);

private:
	FText GetMessageCountText() const;
};

} //namespace
