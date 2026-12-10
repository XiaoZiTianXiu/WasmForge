// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Widgets/SCompoundWidget.h"

struct FMassDebuggerModel;
struct FMassDebuggerQueryData;

class SMassQuery : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SMassQuery){}
		SLATE_ATTRIBUTE(FString, EditName)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedPtr<FMassDebuggerQueryData> InQueryData, TSharedRef<FMassDebuggerModel> InDebuggerModel);

protected:
	TSharedPtr<FMassDebuggerQueryData> QueryData;
};
