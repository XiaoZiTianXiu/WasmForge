// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"
#include "Styling/SlateColor.h"
#include "UObject/NameTypes.h"
#include "Templates/UniquePtr.h"

class FOutputLogStyle
	: public FSlateStyleSet
{
public:
	virtual const FName& GetStyleSetName() const override;

	static const FOutputLogStyle& Get();
	static void Shutdown();
	
	~FOutputLogStyle();

private:
	FOutputLogStyle();

	void OnSettingsChanged(FName PropertyName);
	void UpdateLogTextSize();

	static FName StyleName;
	static TUniquePtr<FOutputLogStyle> Inst;
};
