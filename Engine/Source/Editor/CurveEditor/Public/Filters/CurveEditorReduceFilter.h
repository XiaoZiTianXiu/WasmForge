// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Filters/CurveEditorFilterBase.h"
#include "Misc/FrameRate.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "CurveEditorReduceFilter.generated.h"

class FCurveEditor;
class UObject;
struct FCurveModelID;
struct FKeyHandleSet;

UCLASS(DisplayName="Simplify")
class UCurveEditorReduceFilter : public UCurveEditorFilterBase
{
	GENERATED_BODY()
public:
	UCurveEditorReduceFilter()
	{
		Tolerance = 0.1f;
		bTryRemoveUserSetTangentKeys = false;
		SampleRate = FFrameRate(120,1);
		bKeepOnlyMarkedKeys = false;
	}

protected:
	void ApplyFilter_Impl(TSharedRef<FCurveEditor> InCurveEditor, const TMap<FCurveModelID, FKeyHandleSet>& InKeysToOperateOn, TMap<FCurveModelID, FKeyHandleSet>& OutKeysToSelect) override;
	virtual bool CanApplyFilter_Impl(TSharedRef<FCurveEditor> InCurveEditor) override;

public:
	/** Minimum change in values required for a key to be considered distinct enough to keep. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (EditCondition = "!bKeepOnlyMarkedKeys"))
	float Tolerance;

	/** Flag whether or not to use SampleRate for sampling between evaluated keys, which allows for removing user-tangent keys. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (EditCondition = "!bKeepOnlyMarkedKeys"))
	bool bTryRemoveUserSetTangentKeys;

	/** Rate at which the curve should be sampled to compare against value tolerance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (EditCondition = "bTryRemoveUserSetTangentKeys && !bKeepOnlyMarkedKeys"))
	FFrameRate SampleRate;

	/** Remove every key that is not on a mark or inside a mark range, ignoring the settings above. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (DisplayName = "Keep Only Marks or Mark Ranges"))
	bool bKeepOnlyMarkedKeys;
};