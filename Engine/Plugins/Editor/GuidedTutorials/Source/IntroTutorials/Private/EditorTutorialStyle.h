// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateStyle.h"

class FEditorTutorialStyle :
    public FSlateStyleSet
{
public:
	virtual const FName& GetStyleSetName() const override;

	static const FEditorTutorialStyle& Get();
	static void Shutdown();

	~FEditorTutorialStyle();

private:
	FEditorTutorialStyle();

	static FName StyleName;
	static TUniquePtr<FEditorTutorialStyle> Instance;
};

