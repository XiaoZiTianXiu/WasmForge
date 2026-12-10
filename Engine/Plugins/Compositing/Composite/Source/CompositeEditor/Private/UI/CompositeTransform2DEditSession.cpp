// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeTransform2DEditSession.h"

#include "Containers/ArrayView.h"
#include "ISequencer.h"
#include "KeyPropertyParams.h"
#include "LevelEditorSequencerIntegration.h"
#include "Passes/CompositePassTransform2D.h"
#include "PropertyPath.h"
#include "ScopedTransaction.h"
#include "Templates/Function.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace
{
	// Creating a track evaluates Sequencer immediately, which can overwrite other edited properties
	// with their old animated values. Snapshot only the touched properties, and restore the whole edit
	// before each key and after the last evaluation. Leave unrelated animated properties alone.
	void KeyTransformPropertiesPreservingValues(UCompositePassTransform2D& Pass, TConstArrayView<FProperty*> Properties,
		TFunctionRef<void(FProperty*)> KeyProperty)
	{
		FStructOnScope FinalValues(Pass.GetClass());
		bool bRestoreManualScale = false;
		for (FProperty* Property : Properties)
		{
			Property->CopyCompleteValue_InContainer(FinalValues.GetStructMemory(), &Pass);
			bRestoreManualScale |= Property->GetFName() == GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ManualScale);
		}

		auto RestoreValues = [&]()
		{
			for (FProperty* Property : Properties)
			{
				Property->CopyCompleteValue_InContainer(&Pass, FinalValues.GetStructMemory());
			}
			if (bRestoreManualScale)
			{
				// Sequencer's scale setter also updates the non-animated editor proxy.
				Pass.SetManualScale(Pass.ManualScale);
			}
		};

		for (FProperty* Property : Properties)
		{
			// Includes ScaleMode/crop enable dependencies, excludes non-Interp editor proxies.
			if (Property->HasAnyPropertyFlags(CPF_Interp))
			{
				RestoreValues();
				KeyProperty(Property);
			}
		}
		RestoreValues();
	}

	void AutoKeyProperties(UCompositePassTransform2D* Pass, TConstArrayView<FProperty*> Properties)
	{
		for (const TWeakPtr<ISequencer>& WeakSequencer : FLevelEditorSequencerIntegration::Get().GetSequencers())
		{
			if (TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin(); Sequencer && !Sequencer->IsReadOnly())
			{
				// Restore between Sequencers too: each one may evaluate a different animation.
				KeyTransformPropertiesPreservingValues(*Pass, Properties, [&](FProperty* Property)
				{
					TSharedRef<FPropertyPath> Path = FPropertyPath::CreateEmpty();
					Path->AddProperty(FPropertyInfo(Property));
					TArray<UObject*> Objects = { Pass };
					Sequencer->KeyProperty(FKeyPropertyParams(Objects, *Path, ESequencerKeyMode::AutoKey));
				});
			}
		}
	}
}

FCompositeTransform2DEditSession::FCompositeTransform2DEditSession(
	UCompositePassTransform2D* InPass, const FText& Description, bool bInInteractive)
	: Pass(InPass)
	, Transaction(MakeUnique<FScopedTransaction>(Description))
	, bInteractive(bInInteractive)
{
	check(InPass);
	InPass->Modify();
}

FCompositeTransform2DEditSession::~FCompositeTransform2DEditSession()
{
	Finish();
}

void FCompositeTransform2DEditSession::Notify(FName PropertyName)
{
	if (UCompositePassTransform2D* PassPtr = Pass.Get(); PassPtr && Transaction && !PropertyName.IsNone())
	{
		if (FProperty* Property = FindFProperty<FProperty>(PassPtr->GetClass(), PropertyName))
		{
			ChangedProperties.Add(PropertyName);
			if (bInteractive)
			{
				FPropertyChangedEvent Event(Property, EPropertyChangeType::Interactive);
				PassPtr->PostEditChangeProperty(Event);
			}
		}
	}
}

void FCompositeTransform2DEditSession::Notify(std::initializer_list<FName> PropertyNames)
{
	for (FName PropertyName : PropertyNames)
	{
		Notify(PropertyName);
	}
}

void FCompositeTransform2DEditSession::Finish()
{
	if (!Transaction)
	{
		return;
	}

	// Detach state before calling listeners, which can re-enter finalization or remove the overlay.
	TUniquePtr<FScopedTransaction> FinishingTransaction = MoveTemp(Transaction);
	TSet<FName> Properties = MoveTemp(ChangedProperties);
	ChangedProperties.Reset();
	if (TStrongObjectPtr<UCompositePassTransform2D> PassPtr = Pass.Pin())
	{
		TArray<FProperty*> FinalProperties;
		for (FName PropertyName : Properties)
		{
			if (FProperty* Property = FindFProperty<FProperty>(PassPtr->GetClass(), PropertyName))
			{
				FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
				PassPtr->PostEditChangeProperty(Event);
				FinalProperties.Add(Property);
			}
		}
		// Finish normalization/notifications before capturing the values that all keys must use.
		AutoKeyProperties(PassPtr.Get(), FinalProperties);
	}
	// The transaction includes both the value changes and all resulting Sequencer keys.
}
