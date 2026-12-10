// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Subsystems/MapCheckSubsystem.h"

#include "GameFramework/Actor.h"
#include "Logging/MessageLog.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/UObjectToken.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MapCheckSubsystem)

void UMapCheckSubsystem::LogMapCheckError(AActor* Actor, const FString& Message)
{
	FMessageLog MapCheckMessageLog("MapCheck");
	TSharedRef<FTokenizedMessage> TokenizedMessage = MapCheckMessageLog.Error();
	if (Actor)
	{
		TokenizedMessage->AddToken(FUObjectToken::Create(static_cast<const UObject*>(Actor)));
	}
	TokenizedMessage->AddToken(FTextToken::Create(FText::FromString(Message)));
}

void UMapCheckSubsystem::LogMapCheckWarning(AActor* Actor, const FString& Message)
{
	FMessageLog MapCheckMessageLog("MapCheck");
	TSharedRef<FTokenizedMessage> TokenizedMessage = MapCheckMessageLog.Warning();
	if (Actor)
	{
		TokenizedMessage->AddToken(FUObjectToken::Create(static_cast<const UObject*>(Actor)));
	}
	TokenizedMessage->AddToken(FTextToken::Create(FText::FromString(Message)));
}

void UMapCheckSubsystem::LogMapCheckInfo(AActor* Actor, const FString& Message)
{
	FMessageLog MapCheckMessageLog("MapCheck");
	TSharedRef<FTokenizedMessage> TokenizedMessage = MapCheckMessageLog.Info();
	if (Actor)
	{
		TokenizedMessage->AddToken(FUObjectToken::Create(static_cast<const UObject*>(Actor)));
	}
	TokenizedMessage->AddToken(FTextToken::Create(FText::FromString(Message)));
}
