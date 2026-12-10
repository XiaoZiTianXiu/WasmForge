// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

namespace UE::Editor::CrashDiagnostics
{
	class SFileHyperlink : public SCompoundWidget
	{
	public:
		enum class EOpenAction : uint8
		{
			None,
			OpenFileApplication,
			OpenFolder,
			Auto,
		};

		SLATE_BEGIN_ARGS(SFileHyperlink)
			{}
			SLATE_ATTRIBUTE(FText, TextOverride)
			SLATE_ARGUMENT_DEFAULT(EOpenAction, OpenAction) { EOpenAction::Auto };
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const FString& InPath);

	private:
		EOpenAction GetAction() const;

		void Open() const;

		FText GetToolTipText() const;

	private:
		FString FullPath;
		EOpenAction OpenAction = EOpenAction::Auto;
	};
}
