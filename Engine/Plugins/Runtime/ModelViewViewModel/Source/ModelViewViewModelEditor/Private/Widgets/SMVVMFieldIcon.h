// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Types/MVVMFieldVariant.h"
#include "Widgets/SCompoundWidget.h"

class SLayeredImage;

namespace UE::MVVM
{

class SFieldIcon : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SFieldIcon) {}
		SLATE_ARGUMENT(FMVVMConstFieldVariant, Field)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	void RefreshBinding(const FMVVMConstFieldVariant& Field);

private:
	TSharedPtr<SLayeredImage> LayeredImage;
};

} // namespace UE::MVVM
