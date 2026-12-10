// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifyQueue.h"

#include "UAFNotifyDispatchEntry.generated.h"

class UAnimSequenceBase;

// Base class for shared pointers that can be used in the Source field of FUAFNotifyDispatchEntry
namespace UE::UAF
{
	struct INotifyDispatchSource {};
}

// A notify produced by anim node update, along with info needed for filtering / payload generation.
USTRUCT()
struct FUAFNotifyDispatchEntry
{
	GENERATED_BODY()

	// The engine notify event reference being dispatched.
	UPROPERTY()
	FAnimNotifyEventReference Ref;

	// Total weight of the node that produced this notify. Used by HighestWeight filtering.
	UPROPERTY()
	float Weight = 1.0f;

	// Whether associated node is blending out. Used by MostRecentlyActive filtering.
	UPROPERTY()
	bool bIsBlendingOut = false;

	// The animation sequence the notify came from. Used for Debounce filtering.
	UPROPERTY()
	TObjectPtr<const UAnimSequenceBase> SourceAnim = nullptr;

	// Optional Shared Ptr that can be set to allow for the the keep-alive and stable 
	// addressing of the raw FAnimNotifyEvent pointer that is stored in "Ref". This can
	// be useful if the FAnimNotifyEvent pointer is not tied to some specific UObject but instead
	// is a member of a USTRUCT or normal C++ struct or class.
	TSharedPtr<UE::UAF::INotifyDispatchSource> Source = nullptr;

	// The nearest notify injection site above the node that produced this notify, or null. Always a site node.
	// Only compared, except by the spawn handler while it dispatches the notify's Begin, when the site is alive.
	// A site removes the spawn requests aimed at it when it is destroyed.
	// @TODO: Use FUAFAnimNodePtr once the dispatcher can depend on the UAFAnimNode module.
	const void* InjectionSite = nullptr;
};
