// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWindow.h"
#include "Framework/SlateDelegates.h"

class UAnimGenOfflineBatchImportSettings;

namespace UE::AnimGenOffline
{
	class SAnimGenOfflineBatchImportWindow : public SWindow
	{
	public:
		SLATE_BEGIN_ARGS(SAnimGenOfflineBatchImportWindow)
			{
			}

			SLATE_EVENT(FOnClicked, OnImportButtonClicked)
			SLATE_EVENT(FOnWindowClosed, OnWindowClosed)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, UAnimGenOfflineBatchImportSettings& BatchImportSettings);
	};
} // namespace UE::AnimGenOffline
