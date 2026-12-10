// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::MultiUserClient::Replication
{
	/** Displays a warning triangle */
	class SWarningIcon : public SCompoundWidget
	{
	public:

		SLATE_BEGIN_ARGS(SWarningIcon)
		{}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs);
	};
}


