// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Subsystems/EditorSubsystemBlueprintLibrary.h"
#include "AssetCompilingManager.h"
#include "Containers/Ticker.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "Editor.h"
#include "Misc/DataDrivenPlatformInfoRegistry.h"
#include "ShaderCompiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditorSubsystemBlueprintLibrary)

/*static*/ UEditorSubsystem* UEditorSubsystemBlueprintLibrary::GetEditorSubsystem(TSubclassOf<UEditorSubsystem> Class)
{
	return GEditor ? GEditor->GetEditorSubsystemBase(Class) : nullptr;
}

FName GetPreviewPlatformDropdownName(const FName& PreviewShaderPlatformName, const FName& DeviceProfileName)
{
	// We cannot use the localized name, because it will get cached and not work for other Languages.
	// Instead we take the PreviewShaderPlatformName and remove the postfix and suffix if they are present
	// and concatenate it with the DeviceProfileName if present.

	FString DropdownName = PreviewShaderPlatformName.ToString();
	DropdownName.RemoveFromEnd(TEXT("_Preview"));
	DropdownName.RemoveFromStart(TEXT("SP_"));

	if (DeviceProfileName != NAME_None)
	{
		DropdownName += TEXT(" ") + DeviceProfileName.ToString();
	}

	return FName(DropdownName);
}

namespace UE::Editor::PreviewPlatformWait
{
	// The action owning the current wait
	static TWeakObjectPtr<USetPreviewPlatformAndWaitForCompletionAction> ActiveAction;
	static FTSTicker::FDelegateHandle TickerHandle;
	static constexpr float PollIntervalSeconds = 0.25f;
}

// A live lock owner means a SetPreviewPlatformAndWaitForCompletion is still working on its change.
static bool IsWaitingForPreviewPlatformCompletion()
{
	return UE::Editor::PreviewPlatformWait::ActiveAction.IsValid();
}

TArray<FName> UEditorSubsystemBlueprintLibrary::GetPreviewPlatformOptions()
{
	// We gather all the available PreviewPlatform options from the PreviewPlatformMenu.

	TArray<FName> Outputs;
	for (const FPreviewPlatformMenuItem& Item : FDataDrivenPlatformInfoRegistry::GetAllPreviewPlatformMenuItems())
	{
		FName PreviewNameAndDeviceProfileName = GetPreviewPlatformDropdownName(Item.PreviewShaderPlatformName, Item.DeviceProfileName);
		Outputs.Add(PreviewNameAndDeviceProfileName);
	}

	return Outputs;
}

TArray<FPropertyTextFName> UEditorSubsystemBlueprintLibrary::GetPreviewPlatformOptionsWithFriendlyNames()
{
	TArray<FPropertyTextFName> Outputs;
	for (const FPreviewPlatformMenuItem& Item : FDataDrivenPlatformInfoRegistry::GetAllPreviewPlatformMenuItems())
	{
		FPropertyTextFName& Option = Outputs.AddDefaulted_GetRef();
		Option.ValueString = GetPreviewPlatformDropdownName(Item.PreviewShaderPlatformName, Item.DeviceProfileName);
		Option.DisplayName = GetPreviewPlatformFriendlyName(Item);

		// Commandlets and the null RHI have no friendly names.
		if (Option.DisplayName.IsEmpty())
		{
			Option.DisplayName = FText::FromName(Option.ValueString);
		}
	}

	return Outputs;
}

FText UEditorSubsystemBlueprintLibrary::GetPreviewPlatformFriendlyName(const FPreviewPlatformMenuItem& Item)
{
	const EShaderPlatform ShaderPlatform = FDataDrivenShaderPlatformInfo::GetShaderPlatformFromName(Item.PreviewShaderPlatformName);
	if (ShaderPlatform == SP_NumPlatforms)
	{
		// if the shader platform isn't compiled in, we don't have a friendly name available, so use ugly name
		return FText::FromName(Item.PreviewShaderPlatformName);
	}

	if (!Item.OptionalFriendlyNameOverride.IsEmpty())
	{
		return Item.OptionalFriendlyNameOverride;
	}

	return FDataDrivenShaderPlatformInfo::GetFriendlyName(ShaderPlatform, Item.DeviceProfileName);
}

void UEditorSubsystemBlueprintLibrary::TogglePreviewPlatform()
{
	if (!GEditor)
	{
		return;
	}

	if (IsWaitingForPreviewPlatformCompletion())
	{
		UE_LOGF(LogBlueprint, Warning, "TogglePreviewPlatform ignored: a SetPreviewPlatformAndWaitForCompletion is still in flight");
		return;
	}

	GEditor->TogglePreviewPlatform();
}

// Applies the preview platform matching the menu-entry name; file-local so every caller goes through the guarded BP entry points.
static bool TrySetPreviewPlatformByName(FName PreviewShaderPlatformName)
{
	if (!GEditor)
	{
		return false;
	}

	bool bFoundMatch = false;
	for (const FPreviewPlatformMenuItem& Item : FDataDrivenPlatformInfoRegistry::GetAllPreviewPlatformMenuItems())
	{
		// We check to see if we can find the matching PreviewShaderPlatform DeviceProfile combination in the Preview Platform Menu.

		FName NameToCheck = GetPreviewPlatformDropdownName(Item.PreviewShaderPlatformName, Item.DeviceProfileName);
		if (NameToCheck == PreviewShaderPlatformName)
		{
			EShaderPlatform ShaderPlatform = FDataDrivenShaderPlatformInfo::GetShaderPlatformFromName(Item.PreviewShaderPlatformName);

			if (ShaderPlatform < SP_NumPlatforms)
			{
				const bool bIsDefaultShaderPlatform = FDataDrivenShaderPlatformInfo::GetPreviewShaderPlatformParent(ShaderPlatform) == GMaxRHIShaderPlatform;

				// SetPreviewPlatform refuses this silently, report it here so waiting callers fail instead of stalling.
				if (!bIsDefaultShaderPlatform && !UEditorEngine::HasTargetPlatformSettingsForShaderFormat(Item.ShaderFormat))
				{
					break;
				}

				// Only report success once the change is actually requested; a name match with an
				// unregistered shader platform must fail so waiting callers do not stall forever.
				bFoundMatch = true;

				auto GetPreviewFeatureLevelInfo = [&]()
					{
						if (bIsDefaultShaderPlatform)
						{
							return FPreviewPlatformInfo(GMaxRHIFeatureLevel, GMaxRHIShaderPlatform, NAME_None, NAME_None, NAME_None, false, NAME_None);
						}

						const ERHIFeatureLevel::Type FeatureLevel = GetMaxSupportedFeatureLevel(ShaderPlatform);
						return FPreviewPlatformInfo(FeatureLevel, ShaderPlatform, Item.PlatformName, Item.ShaderFormat, Item.DeviceProfileName, true, Item.PreviewShaderPlatformName);
					};

				FPreviewPlatformInfo PreviewFeatureLevelInfo = GetPreviewFeatureLevelInfo();
				GEditor->SetPreviewPlatform(PreviewFeatureLevelInfo, false);
				break;
			}
		}
	}

	return bFoundMatch;
}

void UEditorSubsystemBlueprintLibrary::SetPreviewPlatform(FName PreviewShaderPlatformName)
{
	if (IsWaitingForPreviewPlatformCompletion())
	{
		UE_LOGF(LogBlueprint, Warning, "SetPreviewPlatform ignored: a SetPreviewPlatformAndWaitForCompletion is still in flight");
		return;
	}

	if (PreviewShaderPlatformName == NAME_None)
	{
		return;
	}

	if (!TrySetPreviewPlatformByName(PreviewShaderPlatformName))
	{
		UE_LOGF(LogBlueprint, Warning, "SetPreviewPlatform could not apply '%ls': unknown PreviewShaderPlatform DeviceProfile combination, its shader platform is not registered in this session, or no target platform settings for it are loaded", *PreviewShaderPlatformName.ToString());
	}
}

FName UEditorSubsystemBlueprintLibrary::GetPreviewPlatformName()
{
	FName PreviewPlatformName = NAME_None;
	if (GEditor)
	{
		FPreviewPlatformInfo PreviewPlatform = GEditor->PreviewPlatform;
		if (PreviewPlatform.bPreviewShaderPlatformActive)
		{
			PreviewPlatformName = GetPreviewPlatformDropdownName(PreviewPlatform.PreviewShaderPlatformName, PreviewPlatform.DeviceProfileName);
		}
	}
	return PreviewPlatformName;
}

void UEditorSubsystemBlueprintLibrary::DisablePreviewPlatform()
{
	if (!GEditor)
	{
		return;
	}

	if (IsWaitingForPreviewPlatformCompletion())
	{
		UE_LOGF(LogBlueprint, Warning, "DisablePreviewPlatform ignored: a SetPreviewPlatformAndWaitForCompletion is still in flight");
		return;
	}

	FPreviewPlatformInfo DisablePreviewPlatformInfo(GMaxRHIFeatureLevel, GMaxRHIShaderPlatform, NAME_None, NAME_None, NAME_None, false, NAME_None);
	GEditor->SetPreviewPlatform(DisablePreviewPlatformInfo, false);
}

void UEditorSubsystemBlueprintLibrary::SetPreviewPlatformAndWaitForCompletion(FName PreviewShaderPlatformName, const FOnPreviewPlatformWaitFinished& OnCompleted, const FOnPreviewPlatformWaitFinished& OnFailed, float NoWorkConfirmationSeconds)
{
	USetPreviewPlatformAndWaitForCompletionAction* Action = USetPreviewPlatformAndWaitForCompletionAction::SetPreviewPlatformAndWaitForCompletion(PreviewShaderPlatformName, NoWorkConfirmationSeconds);

	// Bound before Activate, which can fail synchronously.
	if (OnCompleted.IsBound())
	{
		Action->Completed.Add(OnCompleted);
	}
	if (OnFailed.IsBound())
	{
		Action->Failed.Add(OnFailed);
	}

	Action->Activate();
}

USetPreviewPlatformAndWaitForCompletionAction* USetPreviewPlatformAndWaitForCompletionAction::SetPreviewPlatformAndWaitForCompletion(FName PreviewShaderPlatformName, float NoWorkConfirmationSeconds)
{
	USetPreviewPlatformAndWaitForCompletionAction* Action = NewObject<USetPreviewPlatformAndWaitForCompletionAction>();
	Action->RequestedPlatformName = PreviewShaderPlatformName;
	// A NaN input would slip through Max (all NaN comparisons are false) and disable the confirmation window.
	Action->NoWorkConfirmationSeconds = FMath::IsFinite(NoWorkConfirmationSeconds) ? FMath::Max(0.f, NoWorkConfirmationSeconds) : 0.5f;
	return Action;
}

void USetPreviewPlatformAndWaitForCompletionAction::Activate()
{
	using namespace UE::Editor::PreviewPlatformWait;

	if (!GEditor || IsWaitingForPreviewPlatformCompletion())
	{
		// Actor-hosted graphs silently drop unguarded script events in editor worlds.
		FEditorScriptExecutionGuard ScriptGuard;
		Failed.Broadcast(RequestedPlatformName);

		// A double-Activate on the in-flight owner must not tear down its own live wait.
		if (ActiveAction.Get() != this)
		{
			SetReadyToDestroy();
		}
		return;
	}

	// Take the lock before the synchronous switch: it pumps Slate via a modal slow task, and any
	// re-entrant call during that pump must already see the wait as in flight.
	ActiveAction = this;

	// The editor has no game instance to own async actions; root ourselves until completion. Rooted before the
	// switch, which can collect garbage: a caller outside a graph (C++, Python) holds no reference to the action.
	AddToRoot();

	if (!TrySetPreviewPlatformByName(RequestedPlatformName))
	{
		// Release the lock before broadcasting so a Failed handler can retry immediately (mirrors the Completed path).
		ActiveAction.Reset();

		FEditorScriptExecutionGuard ScriptGuard;
		Failed.Broadcast(RequestedPlatformName);
		SetReadyToDestroy();
		return;
	}

	SecondsWithoutWork = 0.f;
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis = TWeakObjectPtr<USetPreviewPlatformAndWaitForCompletionAction>(this)](float DeltaTime)
	{
		using namespace UE::Editor::PreviewPlatformWait;

		USetPreviewPlatformAndWaitForCompletionAction* Action = WeakThis.Get();
		if (!Action || !GEditor)
		{
			// Editor teardown (or a force-killed action) mid-wait: release everything without broadcasting into dying graphs.
			TickerHandle.Reset();
			if (Action)
			{
				Action->SetReadyToDestroy();
			}
			else
			{
				ActiveAction.Reset();
			}
			return false;
		}

		// Asset compilation matters too: the switch PostEditChanges every loaded texture, and lighting is
		// wrong until the lightmaps among them finish re-encoding for the preview platform.
		if (GShaderCompilingManager->IsCompiling() || FAssetCompilingManager::Get().GetNumRemainingAssets() > 0)
		{
			Action->SecondsWithoutWork = 0.f;
			return true;
		}

		// FTSTicker passes the firing frame's delta rather than the elapsed interval, so credit the poll
		// interval per quiet sample; queues dip to empty between compile batches, hence the window.
		Action->SecondsWithoutWork += PollIntervalSeconds;
		if (Action->SecondsWithoutWork < Action->NoWorkConfirmationSeconds)
		{
			return true;
		}

		TickerHandle.Reset();
		Action->HandlePreviewPlatformChangeComplete();
		return false;
	}), PollIntervalSeconds);
}

void USetPreviewPlatformAndWaitForCompletionAction::SetReadyToDestroy()
{
	using namespace UE::Editor::PreviewPlatformWait;

	// Only the lock owner may release the shared wait state; a rejected instance must not cancel the active wait.
	if (ActiveAction.Get() == this)
	{
		if (TickerHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
			TickerHandle.Reset();
		}
		ActiveAction.Reset();
	}

	RemoveFromRoot();
	Super::SetReadyToDestroy();
}

void USetPreviewPlatformAndWaitForCompletionAction::HandlePreviewPlatformChangeComplete()
{
	using namespace UE::Editor::PreviewPlatformWait;

	// Release the lock before broadcasting so a Completed handler can start the next wait immediately.
	ActiveAction.Reset();

	{
		// The ticker context has no script guard; without one, actor-hosted graphs silently drop the event in editor worlds.
		FEditorScriptExecutionGuard ScriptGuard;
		Completed.Broadcast(UEditorSubsystemBlueprintLibrary::GetPreviewPlatformName());
	}

	// A Completed handler may have re-activated this same action; tearing down would kill that new wait.
	if (ActiveAction.Get() != this)
	{
		SetReadyToDestroy();
	}
}
