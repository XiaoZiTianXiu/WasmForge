// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UObject/WeakObjectPtr.h"
#include "UAF/Workspace/IDebugObjectSelector.h"
#include "Widgets/SCompoundWidget.h"

class UWorld;
struct FActorsInitializedParams;

namespace UE::UAF::Editor
{

	class SDebugObjectSelector : public SCompoundWidget, public IDebugObjectSelector
	{
	public:
		DECLARE_DELEGATE_OneParam(FGetDebugObjects, TArray<FDebugObjectIdentifier>&)
		
		SLATE_BEGIN_ARGS(SDebugObjectSelector)
		{}
			SLATE_EVENT(FGetDebugObjects, GetDebugObjects)
		SLATE_END_ARGS()
    
		void Construct(const FArguments& InArgs);

		virtual ~SDebugObjectSelector() override;

		// IDebugObjectSelector
    	virtual FDebugObjectIdentifier GetDebugObject() const override;
		virtual void SetDebugObject(const FDebugObjectIdentifier& InDebugObject) override;
		virtual FDelegateHandle RegisterOnDebugObjectChanged(FOnDebugObjectChanged::FDelegate InDelegate) override;
		virtual bool UnregisterOnDebugObjectChanged(const FDelegateHandle InHandle) override;
    		
	private:
		TSharedRef<SWidget> ComboBox_OnGenerateWidget(TSharedPtr<FDebugObjectIdentifier> InItem);
		void ComboBox_OnSelectionChanged(TSharedPtr<FDebugObjectIdentifier> NewSelection, ESelectInfo::Type SelectInfo);
		void ComboBox_OnComboBoxOpening();
		
		void RegenerateDebugObjects();

		// A new PIE session replaces every object, so the selection can only carry over by its label. Candidates can
		// appear after a PIE world comes up (late spawns, trace analysis), so matching is retried for a short while
		// before the selection is given up and cleared. Driven by world delegates rather than editor PIE delegates, as
		// the latter live in different places across engine branches.
		void HandleWorldInitializedActors(const FActorsInitializedParams& InParams);
		void HandleWorldBeginTearDown(UWorld* InWorld);
		bool TickReattach(float InDeltaTime);
		bool TryReattach();
		void StopReattach();

		FOnDebugObjectChanged OnDebugObjectChangedDelegate;
		FGetDebugObjects GetDebugObjectsDelegate;
		
		TArray<TSharedPtr<FDebugObjectIdentifier>> DebugObjects;
		TSharedPtr<FDebugObjectIdentifier> Selected;

		// Sentinel option listed first in the combo that clears the selection when picked
		TSharedPtr<FDebugObjectIdentifier> ClearDebugObjectItem;

		FTSTicker::FDelegateHandle ReattachTickerHandle;

		// FPlatformTime::Seconds() after which a pending reattach clears the selection
		double ReattachDeadline = 0.0;
	};
}