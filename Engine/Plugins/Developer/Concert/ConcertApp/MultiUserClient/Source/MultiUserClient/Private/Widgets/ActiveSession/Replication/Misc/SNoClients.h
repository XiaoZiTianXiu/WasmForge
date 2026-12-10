// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SNoClients"

namespace UE::MultiUserClient::Replication
{
	/** Special widget that indicates no clients in widgets that list clients, like ownership reassignment combo box. */
	class SNoClients : public SCompoundWidget
	{
	public:

		static FText GetDisplayText() { return LOCTEXT("None", " - "); }
		
		SLATE_BEGIN_ARGS(SNoClients)
		{}
		SLATE_END_ARGS()
		
		void Construct(const FArguments& InArgs)
		{
			ChildSlot
			[
				SNew(STextBlock)
				.Text(GetDisplayText())
			];
		}
	};
}

#undef LOCTEXT_NAMESPACE