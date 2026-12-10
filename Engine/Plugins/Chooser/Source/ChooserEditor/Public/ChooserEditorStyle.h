// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateStyle.h"

namespace UE::ChooserEditor
{
	
class FChooserEditorStyle : FSlateStyleSet
{
public:
    FChooserEditorStyle();
	static void Initialize();
	static void Shutdown();

	CHOOSEREDITOR_API static const ISlateStyle& Get();

private:

	static TSharedPtr< FChooserEditorStyle > StyleInstance;
};

}
