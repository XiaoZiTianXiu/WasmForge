// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Validation/DisplayClusterConfigEditorValidator.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "DisplayClusterConfigurationTypes.h"
#include "EdGraphToken.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/DataValidation.h"
#include "Misc/UObjectToken.h"
#include "Validation/DisplayClusterConfigurationValidator.h"

namespace UE::DisplayClusterConfigurator::Validation
{
	static EDisplayClusterConfigValidationSeverity ToValidationSeverity(EMessageSeverity::Type Severity)
	{
		switch (Severity)
		{
		case EMessageSeverity::Error:
			return EDisplayClusterConfigValidationSeverity::Error;

		case EMessageSeverity::Warning:
		case EMessageSeverity::PerformanceWarning:
			return EDisplayClusterConfigValidationSeverity::Warning;

		default:
			return EDisplayClusterConfigValidationSeverity::Info;
		}
	}

	/** Builds the message text and finds the first object it refers to. FTokenizedMessage::ToText puts spaces between tokens. */
	static void ConvertTokens(const FTokenizedMessage& TokenizedMessage, FString& OutText, UObject*& OutObject)
	{
		OutText.Reset();
		OutObject = nullptr;

		for (const TSharedRef<IMessageToken>& Token : TokenizedMessage.GetMessageTokens())
		{
			const EMessageToken::Type TokenType = Token->GetType();
			if (TokenType == EMessageToken::Severity)
			{
				continue;
			}

			OutText += Token->ToText().ToString();

			if (OutObject == nullptr)
			{
				if (TokenType == EMessageToken::EdGraph)
				{
					OutObject = const_cast<UObject*>(StaticCastSharedRef<FEdGraphToken>(Token)->GetGraphObject());
				}
				else if (TokenType == EMessageToken::Object)
				{
					OutObject = StaticCastSharedRef<FUObjectToken>(Token)->GetObject().Get();
				}
			}
		}

		OutText.TrimStartAndEndInline();
	}

	TArray<FDisplayClusterConfigValidationMessage> ValidateBlueprintConfig(UDisplayClusterBlueprint* Blueprint)
	{
		TArray<FDisplayClusterConfigValidationMessage> Result;

		UDisplayClusterConfigurationData* ConfigData = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
		if (ConfigData == nullptr)
		{
			return Result;
		}

		// Collect the messages without logging them or annotating graph nodes
		FCompilerResultsLog ValidationLog;
		ValidationLog.bSilentMode = true;
		ValidationLog.bAnnotateMentionedNodes = false;

		// UDisplayClusterConfigurationData_Base::OnPreCompile isn't run: it doesn't report messages, and the one override changes the viewport
		UDisplayClusterConfigurationValidator::ValidateConfiguration(Blueprint, ConfigData, ValidationLog);

		Result.Reserve(ValidationLog.Messages.Num());
		for (const TSharedRef<FTokenizedMessage>& TokenizedMessage : ValidationLog.Messages)
		{
			FDisplayClusterConfigValidationMessage& Message = Result.AddDefaulted_GetRef();
			Message.Severity = ToValidationSeverity(TokenizedMessage->GetSeverity());

			UObject* MessageObject = nullptr;
			ConvertTokens(*TokenizedMessage, Message.Message, MessageObject);
			Message.Object = MessageObject;
		}

		return Result;
	}
}


bool UDisplayClusterConfigEditorValidator::CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InObject, FDataValidationContext& InContext) const
{
	return InObject != nullptr && InObject->IsA<UDisplayClusterBlueprint>();
}

EDataValidationResult UDisplayClusterConfigEditorValidator::ValidateLoadedAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& InContext)
{
	UDisplayClusterBlueprint* Blueprint = Cast<UDisplayClusterBlueprint>(InAsset);
	if (Blueprint == nullptr)
	{
		return EDataValidationResult::NotValidated;
	}

	bool bHasErrors = false;
	for (const FDisplayClusterConfigValidationMessage& Message : UE::DisplayClusterConfigurator::Validation::ValidateBlueprintConfig(Blueprint))
	{
		if (Message.Severity == EDisplayClusterConfigValidationSeverity::Error)
		{
			AssetFails(Blueprint, FText::FromString(Message.Message));
			bHasErrors = true;
		}
		else if (Message.Severity == EDisplayClusterConfigValidationSeverity::Warning)
		{
			AssetWarning(Blueprint, FText::FromString(Message.Message));
		}
	}

	if (!bHasErrors)
	{
		AssetPasses(Blueprint);
	}

	return GetValidationResult();
}
