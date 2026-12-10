// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubsonicGraphPanelPinFactory.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_ExecuteSubsonicEvent.h"
#include "SGraphPinSubsonicEventName.h"


namespace UE::Subsonic::Editor
{
	TSharedPtr<SGraphPin> FSubsonicGraphPanelPinFactory::CreatePin(UEdGraphPin* Pin) const
	{
		if (!Pin)
		{
			return nullptr;
		}

		// Only target the Event pin on UK2Node_ExecuteSubsonicEvent. When the
		// Collection is unresolved the Event pin is a PC_Struct / FGameplayTag
		// and handled by the standard gameplay tag pin widget; this factory
		// only steps in for the PC_Name form that's used when the Collection
		// is resolved.
		if (Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Name)
		{
			return nullptr;
		}

		const UK2Node_ExecuteSubsonicEvent* ExecuteNode =
			Cast<UK2Node_ExecuteSubsonicEvent>(Pin->GetOwningNodeUnchecked());
		if (!ExecuteNode || Pin != ExecuteNode->GetEventPin())
		{
			return nullptr;
		}

		const TArray<FSubsonicEventSignature> Events = ExecuteNode->GetResolvedEvents();
		if (Events.IsEmpty())
		{
			return nullptr;
		}

		TArray<TSharedPtr<FName>> EventNames;
		EventNames.Reserve(Events.Num());
		for (const FSubsonicEventSignature& Sig : Events)
		{
			EventNames.Add(MakeShared<FName>(Sig.EventTag.GetTagName()));
		}

		return SNew(SGraphPinSubsonicEventName, Pin, MoveTemp(EventNames));
	}
} // namespace UE::Subsonic::Editor
