// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAnimatorScriptingPerformanceInternal.h"

#include "Features/IModularFeatures.h"
#include "MetaHumanAnimatorScriptingPerformanceTypes.h"
#include "MetaHumanBodyTrackerInterface.h"
#include "MetaHumanFaceTrackerInterface.h"

namespace UE::MetaHumanAnimatorScripting::Private
{

bool IsDepthSolveAvailable()
{
	return IModularFeatures::Get().IsModularFeatureAvailable(IFaceTrackerNodeImplFactory::GetModularFeatureName());
}

bool IsBodySolveAvailable()
{
	return IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanBodyTrackerInterface::GetModularFeatureName());
}

bool IsFacialControlName(const FString& ControlName)
{
	return ControlName.StartsWith(TEXT("CTRL_expressions_"))
		&& !ControlName.StartsWith(TEXT("CTRL_expressions_tongue"));
}

bool FrameHasFacialControls(const TMap<FString, float>& AnimationData)
{
	for (const TPair<FString, float>& Control : AnimationData)
	{
		if (IsFacialControlName(Control.Key))
		{
			return true;
		}
	}
	return false;
}

/** Stable bracket label for a classified code, taken from the enum itself so the text can never drift from the code. */
static FString GetPerformanceErrorCodeName(EMetaHumanPerformanceErrorCode InErrorCode)
{
	if (const UEnum* ErrorEnum = StaticEnum<EMetaHumanPerformanceErrorCode>())
	{
		return ErrorEnum->GetNameStringByValue(static_cast<int64>(InErrorCode));
	}

	return FString::FromInt(static_cast<int32>(InErrorCode));
}

FString MakePerformanceError(EMetaHumanPerformanceErrorCode InErrorCode, const FString& InDetail, const FString& InNextAction, const FString& InFieldName)
{
	// InvalidParams needs the offending field named in the label itself, since the enumerator alone
	// does not say which parameter was wrong; every other code's label is the enumerator name verbatim.
	const FString Label = InFieldName.IsEmpty()
		? GetPerformanceErrorCodeName(InErrorCode)
		: FString::Printf(TEXT("%s:%s"), *GetPerformanceErrorCodeName(InErrorCode), *InFieldName);
	return FString::Printf(TEXT("[%s] %s %s"), *Label, *InDetail, *InNextAction).TrimEnd();
}

}
