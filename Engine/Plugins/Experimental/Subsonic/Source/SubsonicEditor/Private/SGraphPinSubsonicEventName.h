// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "SGraphPinNameList.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class UEdGraphPin;

namespace UE::Subsonic::Editor
{
	// Pin widget for the Event pin of UK2Node_ExecuteSubsonicEvent when the
	// bound Collection is resolved.
	// Thin subclass of SGraphPinNameList that accepts a pre-built list of event
	// tag names -- the pin factory assembles the list from the node's resolved
	// event signatures so the widget doesn't re-walk the graph.
	class SGraphPinSubsonicEventName : public SGraphPinNameList
	{
	public:
		SLATE_BEGIN_ARGS(SGraphPinSubsonicEventName) { }
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj, TArray<TSharedPtr<FName>> InEventNames);
	};
} // namespace UE::Subsonic::Editor
