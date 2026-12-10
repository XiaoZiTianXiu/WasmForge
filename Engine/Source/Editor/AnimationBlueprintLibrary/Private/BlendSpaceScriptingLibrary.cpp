// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlendSpaceScriptingLibrary.h"

#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "BlendSpaceController.h"
#include "Internationalization/Internationalization.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Logging/LogMacros.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BlendSpaceScriptingLibrary)

#define LOCTEXT_NAMESPACE "BlendSpaceScriptingLibrary"

DEFINE_LOG_CATEGORY_STATIC(LogBlendSpaceScripting, Log, All);

namespace UE::Anim::BlendSpaceScripting
{
	template<typename PayloadType>
	PayloadType CopyPayload(const FBlendSpaceNotifyPayload& Payload)
	{
		const PayloadType* TypedPayload = Payload.Payload.GetPtr<PayloadType>();
		return TypedPayload ? *TypedPayload : PayloadType();
	}
}

UBlendSpaceController* UBlendSpaceScriptingLibrary::GetController(UBlendSpace* BlendSpace)
{
	return UBlendSpaceController::Get(BlendSpace);
}

int32 UBlendSpaceScriptingLibrary::Setup(UBlendSpace* BlendSpace, const TArray<FBlendParameter>& Axes, const TArray<FBlendSample>& Samples)
{
	// As the controller refuses: a log line for editor callers and a script error a script sees as an exception
	auto RefuseSetup = [](const FString& Message)
	{
		UE_LOGF(LogBlendSpaceScripting, Warning, "%ls", *Message);
		UKismetSystemLibrary::RaiseScriptError(Message);
	};

	if (BlendSpace == nullptr)
	{
		RefuseSetup(TEXT("Setup: no blend space given"));
		return INDEX_NONE;
	}

	constexpr int32 MaxAxes = 3;
	if (Axes.Num() > MaxAxes)
	{
		RefuseSetup(FString::Printf(TEXT("%s: Setup takes at most %d axes, %d were given"), *BlendSpace->GetPathName(), MaxAxes, Axes.Num()));
		return INDEX_NONE;
	}

	// A refused set-up restores the samples, but not the sample graphs a blend space graph node rebuilt along the way
	if (BlendSpace->IsAnimGraphBlendSpace())
	{
		RefuseSetup(FString::Printf(TEXT("%s: Setup refused: the blend space of a blend space graph node is edited one operation at a time"), *BlendSpace->GetPathName()));
		return INDEX_NONE;
	}

	UBlendSpaceController* Controller = UBlendSpaceController::Get(BlendSpace);
	if (Controller == nullptr)
	{
		RefuseSetup(FString::Printf(TEXT("%s: Setup refused: a class default object or archetype is not an asset to edit"), *BlendSpace->GetPathName()));
		return INDEX_NONE;
	}

	const FText Title = LOCTEXT("SetupBlendSpace", "Setting up Blend Space");

	auto RestoreBlendSpace = [BlendSpace, SnapshotAxes = TArray<FBlendParameter>(BlendSpace->BlendParameters, UE_ARRAY_COUNT(BlendSpace->BlendParameters)), SnapshotSamples = BlendSpace->SampleData, SnapshotPreviewBasePose = BlendSpace->PreviewBasePose]()
	{
		for (int32 AxisIndex = 0; AxisIndex < SnapshotAxes.Num(); ++AxisIndex)
		{
			BlendSpace->BlendParameters[AxisIndex] = SnapshotAxes[AxisIndex];
		}
		BlendSpace->SampleData = SnapshotSamples;
		BlendSpace->PreviewBasePose = SnapshotPreviewBasePose;
		BlendSpace->PostEditChange();
	};

	bool bSucceeded = true;
	int32 NumAdded = 0;
	{
		// Use one transaction so all edits produce one view refresh.
		FScopedTransaction Transaction(Title);
		Controller->OpenBracket(Title, false);

		// Clear samples before the new axes can reject them.
		bSucceeded = Controller->ClearSamples(false, false);

		for (int32 AxisIndex = 0; AxisIndex < Axes.Num() && bSucceeded; ++AxisIndex)
		{
			bSucceeded = Controller->SetAxisParameter(AxisIndex, Axes[AxisIndex], false, false);
		}

		for (int32 SampleIndex = 0; SampleIndex < Samples.Num() && bSucceeded; ++SampleIndex)
		{
			bSucceeded = Controller->AddSample(Samples[SampleIndex], false, false) != INDEX_NONE;
			NumAdded += bSucceeded ? 1 : 0;
		}

		// Restore inside the bracket, so its listeners refresh on the restored asset
		if (!bSucceeded)
		{
			RestoreBlendSpace();
		}

		Controller->CloseBracket();

		// Canceling the transaction does not undo edits, so it follows the restore
		if (!bSucceeded)
		{
			Transaction.Cancel();
		}
	}

	if (!bSucceeded)
	{
		UE_LOGF(LogBlendSpaceScripting, Warning, "%ls: Setup was refused and the blend space is as it was; the controller's log names the rule", *BlendSpace->GetPathName());
		return INDEX_NONE;
	}

	return NumAdded;
}

FBlendSpaceSamplePayload UBlendSpaceScriptingLibrary::GetSamplePayload(const FBlendSpaceNotifyPayload& Payload)
{
	return UE::Anim::BlendSpaceScripting::CopyPayload<FBlendSpaceSamplePayload>(Payload);
}

FBlendSpaceSampleAddedPayload UBlendSpaceScriptingLibrary::GetSampleAddedPayload(const FBlendSpaceNotifyPayload& Payload)
{
	return UE::Anim::BlendSpaceScripting::CopyPayload<FBlendSpaceSampleAddedPayload>(Payload);
}

FBlendSpaceSampleReplacedPayload UBlendSpaceScriptingLibrary::GetSampleReplacedPayload(const FBlendSpaceNotifyPayload& Payload)
{
	return UE::Anim::BlendSpaceScripting::CopyPayload<FBlendSpaceSampleReplacedPayload>(Payload);
}

FBlendSpaceAxisPayload UBlendSpaceScriptingLibrary::GetAxisPayload(const FBlendSpaceNotifyPayload& Payload)
{
	return UE::Anim::BlendSpaceScripting::CopyPayload<FBlendSpaceAxisPayload>(Payload);
}

#undef LOCTEXT_NAMESPACE
