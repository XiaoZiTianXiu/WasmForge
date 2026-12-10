// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieGraphUtils.h"

#include "AudioMixerDevice.h"
#include "AudioThread.h"
#include "Engine/Engine.h"
#include "Graph/MovieGraphCommon.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphNode.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/MovieGraphBlueprintLibrary.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "HAL/PlatformFileManager.h"
#include "Internationalization/Text.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Char.h"
#include "Misc/CString.h"
#include "MoviePipelineUtils.h"
#include "MovieRenderPipelineCoreModule.h"
#include "String/ParseTokens.h"
#include "UObject/Class.h"

#if WITH_EDITOR
#include "Engine/RendererSettings.h"
#include "Framework/Notifications/NotificationManager.h"
#include "ISettingsEditorModule.h"
#include "Misc/ConfigCacheIni.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#endif // WITH_EDITOR

#define LOCTEXT_NAMESPACE "MovieGraphUtils"

namespace UE::MovieGraph
{
	FString GetUniqueName(const TArray<FString>& InExistingNames, const FString& InBaseName)
	{
		int32 Postfix = 0;
		FString NewName = InBaseName;

		while (InExistingNames.Contains(NewName))
		{
			Postfix++;
			NewName = FString::Format(TEXT("{0} {1}"), {InBaseName, Postfix});
		}

		return NewName;
	}

	bool ResolveConnectedPinValue(UMovieGraphPin* InFromPin, const TArray<UMovieGraphPin*>& InConnectedPins, const FMovieGraphEvaluationContext& InEvaluationContext, FString& OutResolvedValue)
	{
		// Each pin that might provide the value, along with the subgraph stack that was in effect when the pin was reached. Following the
		// connection can enter and leave subgraphs, and a node that resolves its own inputs (eg, an operator in a subgraph whose input comes
		// from the subgraph's Inputs node) needs the stack of the graph that it lives in.
		using FSubgraphStack = TArray<TObjectPtr<const UMovieGraphSubgraphNode>>;
		TArray<TPair<UMovieGraphPin*, FSubgraphStack>> ConnectionPath;

		// Iterate up the connection chain and find all pins which might have a value that can be resolved.
		FMovieGraphEvaluationContext ValueConnectionContext;
		ValueConnectionContext.PinBeingFollowed = InFromPin;
		ValueConnectionContext.SubgraphStack = InEvaluationContext.SubgraphStack;

		TArray<UMovieGraphPin*> ConnectedValuePins = InConnectedPins;
		while (!ConnectedValuePins.IsEmpty())
		{
			UMovieGraphPin* ConnectedValuePin = ConnectedValuePins[0];
			if (!ensureMsgf(ConnectedValuePin, TEXT("Found an invalid pin on node '%s'."), *InFromPin->Node->GetName()))
			{
				// Can't continue following the connection chain if an invalid pin was found
				break;
			}

			if (ConnectionPath.ContainsByPredicate([ConnectedValuePin, &ValueConnectionContext](const TPair<UMovieGraphPin*, FSubgraphStack>& InEntry)
			{
				return (InEntry.Key == ConnectedValuePin) && (InEntry.Value == ValueConnectionContext.SubgraphStack);
			}))
			{
				// Recursive connection found
				UE_LOGF(LogMovieRenderPipeline, Warning, "Found a cycle when following the data connection on pin '%ls' for node '%ls'. Value will not be resolved.",
					*ConnectedValuePin->Properties.Label.ToString(), *InFromPin->Node->GetName());
				return false;
			}

			// For the connected value to be used, the types must be compatible and the node the value is originating from must be enabled.
			// Only output pins provide values; an input pin on the path (eg, a subgraph node's input) is only passed through, and resolving it
			// by name could pick up an unrelated output that shares its name.
			if (!ConnectedValuePin->IsInputPin() && InFromPin->IsTypeCompatibleWith(ConnectedValuePin) && ConnectedValuePin->Node && !ConnectedValuePin->Node->IsDisabled())
			{
				ConnectionPath.Emplace(ConnectedValuePin, ValueConnectionContext.SubgraphStack);
			}

			ValueConnectionContext.PinBeingFollowed = ConnectedValuePin;
			ConnectedValuePins = ConnectedValuePin->Node->EvaluatePinsToFollow(ValueConnectionContext);
		}

		if (ConnectionPath.IsEmpty())
		{
			return false;
		}

		FMovieGraphEvaluationContext ResolveContext;
		ResolveContext.UserContext = InEvaluationContext.UserContext;
		ResolveContext.ValueResolutionStack = InEvaluationContext.ValueResolutionStack;

		// Work backwards and use the most upstream value that can be resolved. The most upstream value wins. For example, if a node has an
		// exposed pin, that pin is connected to a subgraph's input, and that input is then connected to a variable node in the parent graph,
		// then the variable node's value should be used if it can be resolved, not the subgraph's input value.
		for (int32 Index = ConnectionPath.Num() - 1; Index >= 0; --Index)
		{
			const UMovieGraphPin* ConnectedPin = ConnectionPath[Index].Key;
			ResolveContext.SubgraphStack = ConnectionPath[Index].Value;

			FString ResolvedValue;
			if (ConnectedPin->Node->ResolveValueForOutputPin(ConnectedPin->Properties.Label, ResolveContext, ResolvedValue))
			{
				OutResolvedValue = MoveTemp(ResolvedValue);
				return true;
			}
		}

		return false;
	}

	bool ResolveInputPinValue(const UMovieGraphNode* InNode, const FName& InPinName, const FMovieGraphEvaluationContext& InContext, FString& OutResolvedValue)
	{
		UMovieGraphPin* InputPin = InNode ? InNode->GetInputPin(InPinName, EMovieGraphPinQueryRequirement::BuiltIn) : nullptr;
		if (!InputPin)
		{
			return false;
		}

		constexpr bool bFollowRerouteConnections = true;
		UMovieGraphPin* ConnectedPin = InputPin->GetFirstConnectedPin(bFollowRerouteConnections);
		if (!ConnectedPin)
		{
			return false;
		}

		return ResolveConnectedPinValue(InputPin, {ConnectedPin}, InContext, OutResolvedValue);
	}

	FString GetValueTypeName(const EMovieGraphValueType InValueType)
	{
		return StaticEnum<EMovieGraphValueType>()->GetNameStringByValue(static_cast<int64>(InValueType));
	}

	bool ParseBool(const FString& InValue, bool& bOutValue)
	{
		// FDefaultValueHelper::ParseBool() reads a whole number with a leading zero as octal, so eg "08" would be false
		const FString Value = InValue.TrimStartAndEnd();
		if (Value.Equals(TEXT("true"), ESearchCase::IgnoreCase))
		{
			bOutValue = true;
			return true;
		}

		if (Value.Equals(TEXT("false"), ESearchCase::IgnoreCase))
		{
			bOutValue = false;
			return true;
		}

		int64 IntegerValue = 0;
		if (ParseInteger(Value, IntegerValue))
		{
			bOutValue = (IntegerValue != 0);
			return true;
		}

		return false;
	}

	bool ParseInteger(const FString& InValue, int64& OutValue)
	{
		// FDefaultValueHelper::ParseInt64() reads a leading zero as octal and wraps on overflow, and LexTryParseString() ignores trailing text
		const TCHAR* Start = *InValue;
		const bool bIsNegative = (*Start == TEXT('-'));
		const TCHAR* Digits = Start + ((bIsNegative || (*Start == TEXT('+'))) ? 1 : 0);
		if (!FChar::IsDigit(*Digits))
		{
			return false;
		}

		TCHAR* End = nullptr;
		const uint64 Magnitude = FCString::Strtoui64(Digits, &End, 10);

		// Unsigned overflow saturates to MAX_uint64, which is above either signed magnitude limit
		const uint64 MaxMagnitude = static_cast<uint64>(MAX_int64) + (bIsNegative ? 1 : 0);
		if ((End != Start + InValue.Len()) || (Magnitude > MaxMagnitude))
		{
			return false;
		}

		if (bIsNegative)
		{
			OutValue = (Magnitude == MaxMagnitude) ? MIN_int64 : -static_cast<int64>(Magnitude);
		}
		else
		{
			OutValue = static_cast<int64>(Magnitude);
		}

		return true;
	}

	bool ParseFloatingPoint(const FString& InValue, double& OutValue)
	{
		// FDefaultValueHelper::ParseDouble() accepts values without digits (eg, "." or "e5") as zero, so validate the format here. Atod() accepts
		// trailing garbage and returns zero for anything it can't parse.
		const TCHAR* Char = *InValue;
		if ((*Char == TEXT('-')) || (*Char == TEXT('+')))
		{
			++Char;
		}

		bool bHasDigits = false;
		while (FChar::IsDigit(*Char))
		{
			bHasDigits = true;
			++Char;
		}

		if (*Char == TEXT('.'))
		{
			++Char;
			while (FChar::IsDigit(*Char))
			{
				bHasDigits = true;
				++Char;
			}
		}

		if (!bHasDigits)
		{
			return false;
		}

		if ((*Char == TEXT('e')) || (*Char == TEXT('E')))
		{
			++Char;
			if ((*Char == TEXT('-')) || (*Char == TEXT('+')))
			{
				++Char;
			}

			if (!FChar::IsDigit(*Char))
			{
				return false;
			}

			while (FChar::IsDigit(*Char))
			{
				++Char;
			}
		}

		if (*Char != TEXT('\0'))
		{
			return false;
		}

		OutValue = FCString::Atod(*InValue);
		return FMath::IsFinite(OutValue);
	}

	FText ParseText(const FString& InValue)
	{
		FText Text;
		if (!FTextStringHelper::ReadFromBuffer(*InValue, Text))
		{
			Text = FText::FromString(InValue);
		}

		return Text;
	}

	bool ParseEnum(const FString& InValue, const UEnum* InEnum, int64& OutValue)
	{
		if (!InEnum)
		{
			return false;
		}

		if (InEnum->HasAnyEnumFlags(EEnumFlags::Flags))
		{
			// Combined flags are exported as their names joined with " | ", and no flags as an empty string (see UEnum::GetValueOrBitfieldAsString())
			if (InValue.IsEmpty() || InValue.Contains(TEXT("|")))
			{
				// GetValueOrBitfieldFromString() skips empty names, which would accept a malformed combination such as "|" or "A || B"
				bool bHasEmptyFlagName = false;
				if (!InValue.IsEmpty())
				{
					UE::String::ParseTokens(InValue, TEXT('|'), [&bHasEmptyFlagName](const FStringView InFlagName)
					{
						bHasEmptyFlagName |= InFlagName.TrimStartAndEnd().IsEmpty();
					});
				}

				if (bHasEmptyFlagName)
				{
					return false;
				}

				OutValue = InEnum->GetValueOrBitfieldFromString(InValue);
				return OutValue != INDEX_NONE;
			}

			// A combination (or no flags) given as a number isn't an enumerator, but is valid if it only uses the enum's flags
			int64 KnownFlags = 0;
			const int32 NumEnumerators = InEnum->NumEnums() - (InEnum->ContainsExistingMax() ? 1 : 0);
			for (int32 Index = 0; Index < NumEnumerators; ++Index)
			{
				KnownFlags |= InEnum->GetValueByIndex(Index);
			}

			if (ParseInteger(InValue, OutValue) && (OutValue >= 0) && ((OutValue & ~KnownFlags) == 0))
			{
				return true;
			}
		}

		OutValue = InEnum->GetValueByNameString(InValue);
		for (int32 Index = 0; (OutValue == INDEX_NONE) && (Index < InEnum->NumEnums()); ++Index)
		{
			if (InEnum->GetDisplayNameTextByIndex(Index).ToString() == InValue)
			{
				OutValue = InEnum->GetValueByIndex(Index);
			}
		}

		if ((OutValue == INDEX_NONE) && ParseInteger(InValue, OutValue) && !InEnum->IsValidEnumValue(OutValue))
		{
			OutValue = INDEX_NONE;
		}

		return OutValue != INDEX_NONE;
	}

	namespace Audio
	{
		FAudioDevice* GetAudioDeviceFromWorldContext(const UObject* InWorldContextObject)
		{
			const UWorld* ThisWorld = GEngine->GetWorldFromContextObject(InWorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
			if (!ThisWorld || !ThisWorld->bAllowAudioPlayback || (ThisWorld->GetNetMode() == NM_DedicatedServer))
			{
				return nullptr;
			}

			return ThisWorld->GetAudioDeviceRaw();
		}

		::Audio::FMixerDevice* GetAudioMixerDeviceFromWorldContext(const UObject* InWorldContextObject)
		{
			if (FAudioDevice* AudioDevice = GetAudioDeviceFromWorldContext(InWorldContextObject))
			{
				return static_cast<::Audio::FMixerDevice*>(AudioDevice);
			}

			return nullptr;
		}

		bool IsMoviePipelineAudioOutputSupported(const UObject* InWorldContextObject)
		{
			const ::Audio::FMixerDevice* MixerDevice = GetAudioMixerDeviceFromWorldContext(InWorldContextObject);
			const ::Audio::IAudioMixerPlatformInterface* AudioMixerPlatform = MixerDevice ? MixerDevice->GetAudioMixerPlatform() : nullptr;

			// If the current audio mixer is non-realtime, audio output is supported
			if (AudioMixerPlatform && AudioMixerPlatform->IsNonRealtime())
			{
				return true;
			}

			// If there is no async audio processing (e.g. we're in the editor), it's possible to create a new non-realtime audio mixer
			if (!FAudioThread::IsUsingThreadedAudio())
			{
				return true;
			}

			// Otherwise, we can't support audio output
			return false;
		}
	}

	namespace Capture
	{
		FString PrepareCapturePath(
			const UMovieGraphPipeline* InPipeline,
			const TObjectPtr<UMovieGraphEvaluatedConfig>& InEvaluatedConfig,
			const FString& InPathFormat, const FString& InExt, bool InForShot)
		{
			check(InEvaluatedConfig);
			check(InPipeline);

			constexpr bool bIncludeCDOs = true;
			constexpr bool bExactMatch = true;
			const UMovieGraphGlobalOutputSettingNode* OutputSetting =
				InEvaluatedConfig->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(UMovieGraphSettingNode::GlobalsPinName, bIncludeCDOs, bExactMatch);
			FString FileNameFormatString = OutputSetting->OutputDirectory.Path / InPathFormat;

			const bool bOverwriteExistingOutput = OutputSetting->bOverwriteExistingOutput;

			// Generate a filename for this encoded file
			TMap<FString, FString> FormatOverrides;
			FormatOverrides.Add(TEXT("ext"), InExt);

			FMovieGraphRenderDataIdentifier TempRenderDataIdentifier;
			TempRenderDataIdentifier.RootBranchName = UMovieGraphSettingNode::GlobalsPinName;

			FMovieGraphFilenameResolveParams Params = FMovieGraphFilenameResolveParams::MakeResolveParams(
				TempRenderDataIdentifier, InPipeline, InEvaluatedConfig, InPipeline->GetCurrentTraversalContext(InForShot), FormatOverrides);

			FMovieGraphResolveArgs FinalFormatArgs;
			constexpr bool bIncludeRenderPass = false;
			const bool bTestFrameNumber = InForShot;
			constexpr bool bIncludeCameraName = false;
			UE::MoviePipeline::ValidateOutputFormatString(FileNameFormatString, bIncludeRenderPass, bTestFrameNumber, bIncludeCameraName);
			FString FinalPath = UMovieGraphBlueprintLibrary::ResolveFilenameFormatArguments(FileNameFormatString, Params, FinalFormatArgs);

			if (FPaths::IsRelative(FinalPath))
			{
				FinalPath = FPaths::ConvertRelativePathToFull(FinalPath);
			}

			if (bOverwriteExistingOutput)
			{
				if (FPlatformFileManager::Get().GetPlatformFile().DirectoryExists(*FinalPath))
				{
					FPlatformFileManager::Get().GetPlatformFile().DeleteDirectoryRecursively(*FinalPath);
				} 
				else if (!UE::MoviePipeline::CanWriteToFile(*FinalPath, false)) // false otherwise it will always return true
				{
					FPlatformFileManager::Get().GetPlatformFile().DeleteFile(*FinalPath);
				}
			}

			return FinalPath;
		}
	}

#if WITH_EDITOR
	void UpdateDependentPropertyInConfigFile(URendererSettings* RendererSettings, FProperty* RendererProperty)
	{
		FString RelativePath = RendererSettings->GetDefaultConfigFilename();
		FString FullPath = FPaths::ConvertRelativePathToFull(RelativePath);

		const bool bIsWriteable = !FPlatformFileManager::Get().GetPlatformFile().IsReadOnly(*FullPath);

		if (!bIsWriteable)
		{
			FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*FullPath, false);
		}

		RendererSettings->UpdateSinglePropertyInConfigFile(RendererProperty, RendererSettings->GetDefaultConfigFilename());

		// Restore original state for source control
		if (!bIsWriteable)
		{
			FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*FullPath, true);
		}
	}

	void ValidateAlphaProjectSettings(const FText& InRequestingFeatureName, bool bMandatePrimitiveAlphaHoldout)
	{
		URendererSettings* RendererSettings = GetMutableDefault<URendererSettings>();
		check(RendererSettings);

		const bool bAlphaOutputMissing = !RendererSettings->bEnableAlphaChannelInPostProcessing;
		const bool bPrimitiveHoldoutMissing = bMandatePrimitiveAlphaHoldout ? !RendererSettings->bDeferredSupportPrimitiveAlphaHoldout : false;

		if (bAlphaOutputMissing || bPrimitiveHoldoutMissing)
		{
			static TWeakPtr<SNotificationItem> NotificationItem;

			const FText AlphaOutputSettingOption = LOCTEXT("MovieAlphaSetting_AlphaOutput", "\n- Alpha Output");
			const FText PrimitiveHoldoutSettingOption = LOCTEXT("MovieAlphaSetting_PrimitiveHoldout", "\n- Support Primitive Alpha Holdout");
			const FText MovieAlphaText = FText::Format(LOCTEXT("MovieAlphaSettingPrompt", "The 'Support Primitive Alpha Holdout' project setting w/ 'Alpha Ouput' must be enabled for Movie Render Graph's {0}.\n\nWarning: update can add renderer performance costs."), InRequestingFeatureName);
			const FText MovieAlphaConfirmText = LOCTEXT("MovieAlphaSettingConfirm", "Enable (DefaultEngine.ini)");
			const FText MovieAlphaCancelText = LOCTEXT("MovieAlphaSettingCancel", "Not Now");

			/** Utility functions for notifications */
			struct FSuppressDialogOptions
			{
				static bool ShouldSuppressModal()
				{
					bool bSuppressNotification = false;
					GConfig->GetBool(TEXT("MovieRenderPipeline"), TEXT("SuppressMovieRenderPipelineAlphaPromptNotification"), bSuppressNotification, GEditorPerProjectIni);
					return bSuppressNotification;
				}

				static ECheckBoxState GetDontAskAgainCheckBoxState()
				{
					return ShouldSuppressModal() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				}

				static void OnDontAskAgainCheckBoxStateChanged(ECheckBoxState NewState)
				{
					// If the user selects to not show this again, set that in the config so we know about it in between sessions
					const bool bSuppressNotification = (NewState == ECheckBoxState::Checked);
					GConfig->SetBool(TEXT("MovieRenderPipeline"), TEXT("SuppressMovieRenderPipelineAlphaPromptNotification"), bSuppressNotification, GEditorPerProjectIni);
				}
			};

			// If the user has specified to suppress this pop up, then just early out and exit
			if (FSuppressDialogOptions::ShouldSuppressModal())
			{
				return;
			}

			FSimpleDelegate OnConfirmDelegate = FSimpleDelegate::CreateLambda(
				[RendererSettings, bAlphaOutputMissing, bPrimitiveHoldoutMissing]()
				{
					if (IsValid(RendererSettings))
					{
						if (bAlphaOutputMissing)
						{
							FProperty* Property = RendererSettings->GetClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(URendererSettings, bEnableAlphaChannelInPostProcessing));
							RendererSettings->PreEditChange(Property);

							RendererSettings->bEnableAlphaChannelInPostProcessing = true;

							FPropertyChangedEvent PropertyChangedEvent(Property, EPropertyChangeType::ValueSet, { RendererSettings });
							RendererSettings->PostEditChangeProperty(PropertyChangedEvent);
							UpdateDependentPropertyInConfigFile(RendererSettings, Property);
						}

						if (bPrimitiveHoldoutMissing)
						{
							FProperty* Property = RendererSettings->GetClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(URendererSettings, bDeferredSupportPrimitiveAlphaHoldout));
							RendererSettings->PreEditChange(Property);

							RendererSettings->bDeferredSupportPrimitiveAlphaHoldout = true;

							FPropertyChangedEvent PropertyChangedEvent(Property, EPropertyChangeType::ValueSet, { RendererSettings });
							RendererSettings->PostEditChangeProperty(PropertyChangedEvent);
							UpdateDependentPropertyInConfigFile(RendererSettings, Property);

							// SupportPrimitiveAlphaHoldout requires shader recompilation, ask for a restart.
							FModuleManager::GetModuleChecked<ISettingsEditorModule>("SettingsEditor").OnApplicationRestartRequired();
						}

						if (TSharedPtr<SNotificationItem> Item = NotificationItem.Pin())
						{
							Item->SetCompletionState(SNotificationItem::CS_Success);
							Item->ExpireAndFadeout();
						}

						NotificationItem.Reset();
					}
				}
			);

			FSimpleDelegate OnCancelDelegate = FSimpleDelegate::CreateLambda([]
				{
					if (TSharedPtr<SNotificationItem> Item = NotificationItem.Pin())
					{
						Item->SetCompletionState(SNotificationItem::CS_None);
						Item->ExpireAndFadeout();
					}

					NotificationItem.Reset();
				}
			);

			FNotificationInfo Info(MovieAlphaText);
			Info.bFireAndForget = false;
			Info.bUseLargeFont = false;
			Info.bUseThrobber = false;
			Info.bUseSuccessFailIcons = false;
			Info.ButtonDetails.Add(FNotificationButtonInfo(MovieAlphaConfirmText, FText(), OnConfirmDelegate));
			Info.ButtonDetails.Add(FNotificationButtonInfo(MovieAlphaCancelText, FText(), OnCancelDelegate));

			// Add a "Don't show this again" option
			Info.CheckBoxState = TAttribute<ECheckBoxState>::Create(&FSuppressDialogOptions::GetDontAskAgainCheckBoxState);
			Info.CheckBoxStateChanged = FOnCheckStateChanged::CreateStatic(&FSuppressDialogOptions::OnDontAskAgainCheckBoxStateChanged);
			Info.CheckBoxText = LOCTEXT("DefaultCheckBoxMessage", "Don't show this again");

			if (TSharedPtr<SNotificationItem> Item = NotificationItem.Pin())
			{
				Item->ExpireAndFadeout();
			}

			NotificationItem = FSlateNotificationManager::Get().AddNotification(Info);

			if (TSharedPtr<SNotificationItem> Item = NotificationItem.Pin())
			{
				Item->SetCompletionState(SNotificationItem::CS_Pending);
			}
		}
	}
#endif
}

#undef LOCTEXT_NAMESPACE // "MovieGraphUtils"
