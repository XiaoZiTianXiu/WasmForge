// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFInBranchWindowCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "Module/AnimNextModuleInstance.h"
#include "Notifies/UAFBranchWindowNotifyState.h"
#include "Notify/UAFNotifyDispatchEntry.h"
#include "StateTreeExecutionContext.h"
#include "UAFAssetInstance.h"

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFInBranchWindowCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	FUAFAssetInstance* Instance = ConditionHelpers::GetVariablesOwner(Context, ContextHandle);
	if (Instance == nullptr)
	{
		return false;
	}

	FAnimNextModuleInstance* ModuleInstance = Instance->GetRootInstance();
	if (ModuleInstance == nullptr)
	{
		return false;
	}

	// Read-only: do not create the dispatcher from a condition. No dispatcher means no active windows.
	const FUAFNotifyDispatcherComponent* Dispatcher = ModuleInstance->TryGetComponent<FUAFNotifyDispatcherComponent>();
	if (Dispatcher == nullptr)
	{
		return false;
	}

	TArray<const FUAFNotifyDispatchEntry*> ActiveSpans;
	Dispatcher->GetActiveNotifySpans(UUAFBranchWindowNotifyState::StaticClass(), Mode, ActiveSpans);

	for (const FUAFNotifyDispatchEntry* Entry : ActiveSpans)
	{
		const FAnimNotifyEvent* NotifyEvent = Entry->Ref.GetNotify();
		const UUAFBranchWindowNotifyState* Window = NotifyEvent ? Cast<UUAFBranchWindowNotifyState>(NotifyEvent->NotifyStateClass) : nullptr;
		if (Window != nullptr && Window->WindowTag.MatchesTag(WindowTag))
		{
			return true;
		}
	}

	return false;
}

#if WITH_EDITOR

FText FUAFInBranchWindowCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText ModeText = (Mode == ENotifyQueryMode::Predicted)
		? LOCTEXT("BranchWindowPredicted", "Predicted")
		: LOCTEXT("BranchWindowPrevious", "Previous");

	const FText TagText = WindowTag.IsValid()
		? FText::FromName(WindowTag.GetTagName())
		: LOCTEXT("BranchWindowNoTag", "<none>");

	return FText::FormatNamed(
		LOCTEXT("InBranchWindow", "In Branch Window {Tag} ({Mode})"),
		TEXT("Tag"), TagText,
		TEXT("Mode"), ModeText);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
