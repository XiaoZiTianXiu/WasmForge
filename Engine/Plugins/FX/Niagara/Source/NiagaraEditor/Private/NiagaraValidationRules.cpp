// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraValidationRules.h"

#include "NiagaraClipboard.h"
#include "NiagaraComponentRendererProperties.h"
#include "NiagaraDataInterfaceCamera.h"
#include "NiagaraDataInterfaceSkeletalMesh.h"
#include "NiagaraDataInterfaceUtilities.h"
#include "NiagaraEditorSettings.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSettings.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystemImpl.h"
#include "NiagaraSystemEditorData.h"
#include "DataInterface/NiagaraDataInterfaceActorComponent.h"
#include "Stateless/NiagaraStatelessEmitter.h"
#include "Stateless/NiagaraStatelessModule.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/Stack/NiagaraStackEmitterSettingsGroup.h"
#include "ViewModels/Stack/NiagaraStackFunctionInput.h"
#include "ViewModels/Stack/NiagaraStackModuleItem.h"
#include "ViewModels/Stack/NiagaraStackRendererItem.h"
#include "ViewModels/Stack/NiagaraStackSystemPropertiesItem.h"
#include "ViewModels/Stack/NiagaraStackViewModel.h"
#include "ViewModels/NiagaraEmitterViewModel.h"

#include "AssetToolsModule.h"
#include "BodySetupEnums.h"
#include "DeviceProfiles/DeviceProfile.h"
#include "DeviceProfiles/DeviceProfileManager.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "FileHelpers.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraNodeParameterMapFor.h"
#include "ObjectEditorUtils.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/BodySetup.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraValidationRules)

#define LOCTEXT_NAMESPACE "NiagaraValidationRules"

bool NiagaraValidation::HasValidationRules(UNiagaraSystem* NiagaraSystem)
{
	if ( NiagaraSystem != nullptr )
	{
		if (const UNiagaraEditorSettings* EditorSettings = GetDefault<UNiagaraEditorSettings>())
		{
			for (const TSoftObjectPtr<UNiagaraValidationRuleSet>& ValidationRuleSetPtr : EditorSettings->DefaultValidationRuleSets)
			{
				const UNiagaraValidationRuleSet* ValidationRuleSet = ValidationRuleSetPtr.LoadSynchronous();
				if (ValidationRuleSet != nullptr && ValidationRuleSet->HasAnyRules())
				{
					return true;
				}
			}
		}

		if (UNiagaraEffectType* EffectType = NiagaraSystem->GetEffectType())
		{
			for (UNiagaraValidationRule* Rule : EffectType->ValidationRules)
			{
				if (Rule && Rule->IsEnabled())
				{
					return true;
				}
			}

			for (UNiagaraValidationRuleSet* ValidationRuleSet : EffectType->ValidationRuleSets)
			{
				if (ValidationRuleSet != nullptr && ValidationRuleSet->HasAnyRules())
				{
					return true;
				}
			}
		}
	}
	return false;
}

static void ForEachEmitterInContext(const FNiagaraValidationContext& Context, TFunctionRef<void(const FVersionedNiagaraEmitter&, UNiagaraStackEmitterPropertiesItem*)> Callback)
{
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleViewModel : EmitterHandleViewModels)
	{
		const FVersionedNiagaraEmitter VersionedEmitter = EmitterHandleViewModel->GetEmitterHandle()->GetInstance();
		if (IsValid(VersionedEmitter.Emitter) == false)
		{
			continue;
		}

		UNiagaraStackEmitterPropertiesItem* EmitterProperties = NiagaraValidation::GetStackEntry<UNiagaraStackEmitterPropertiesItem>(EmitterHandleViewModel->GetEmitterStackViewModel());
		Callback(VersionedEmitter, EmitterProperties);
	}
}

// --------------------------------------------------------------------------------------------------------------------------------------------

void NiagaraValidation::ValidateAllRulesInSystem(TSharedPtr<FNiagaraSystemViewModel> SysViewModel, TFunction<void(const FNiagaraValidationResult& Result)> ResultCallback)
{
	if (SysViewModel == nullptr)
	{
		return;
	}

	FNiagaraValidationContext Context;
	Context.ViewModel = SysViewModel;
	TArray<FNiagaraValidationResult> NiagaraValidationResults;
	
	UNiagaraSystem& NiagaraSystem = SysViewModel->GetSystem();

	// Helper function
	const auto& ExecuteValidateRules =
		[&](TConstArrayView<TObjectPtr<UNiagaraValidationRule>> ValidationRules)
		{
			for (const UNiagaraValidationRule* ValidationRule : ValidationRules)
			{
				if (ValidationRule && ValidationRule->IsEnabled())
				{
					ValidationRule->CheckValidity(Context, NiagaraValidationResults);
				}
		}
	};

	// Validate Global Rules
	if (const UNiagaraEditorSettings* EditorSettings = GetDefault<UNiagaraEditorSettings>())
	{
		for (const TSoftObjectPtr<UNiagaraValidationRuleSet>& ValidationRuleSetPtr : EditorSettings->DefaultValidationRuleSets)
		{
			if (const UNiagaraValidationRuleSet* ValidationRuleSet = ValidationRuleSetPtr.LoadSynchronous())
			{
				ExecuteValidateRules(ValidationRuleSet->ValidationRules);
			}
		}
	}

	// Validate EffectType Rules
	if (UNiagaraEffectType* EffectType = NiagaraSystem.GetEffectType())
	{
		ExecuteValidateRules(EffectType->ValidationRules);
		for (UNiagaraValidationRuleSet* ValidationRuleSet : EffectType->ValidationRuleSets)
		{
			if (ValidationRuleSet != nullptr)
			{
				ExecuteValidateRules(ValidationRuleSet->ValidationRules);
			}
		}
	}

	// Validate Module Specific Rules
	TArray<UNiagaraStackModuleItem*> StackModuleItems =	NiagaraValidation::GetAllStackEntriesInSystem<UNiagaraStackModuleItem>(Context.ViewModel);
	for (UNiagaraStackModuleItem* Module : StackModuleItems)
	{
		if (Module && Module->GetIsEnabled())
		{
			if (UNiagaraScript* Script = Module->GetModuleNode().FunctionScript)
			{
				Context.Source = Module;
				for (UNiagaraValidationRule* ValidationRule : Script->ValidationRules)
				{
					if (ValidationRule && ValidationRule->IsEnabled())
					{
						ValidationRule->CheckValidity(Context, NiagaraValidationResults);
					}
				}
			}
		}
	}

	// process results
	for (const FNiagaraValidationResult& Result : NiagaraValidationResults)
	{
		ResultCallback(Result);
	}
}

UNiagaraStackRendererItem* NiagaraValidation::GetRendererStackItem(UNiagaraStackViewModel* StackViewModel, UNiagaraRendererProperties* RendererProperties)
{
	TArray<UNiagaraStackRendererItem*> RendererItems = NiagaraValidation::GetStackEntries<UNiagaraStackRendererItem>(StackViewModel);
	for (UNiagaraStackRendererItem* Item : RendererItems)
	{
		if (Item->GetRendererProperties() == RendererProperties)
		{
			return Item;
		}
	}
	return nullptr;
}

void NiagaraValidation::AddGoToFXTypeLink(FNiagaraValidationResult& Result, UNiagaraEffectType* FXType)
{
	if (FXType == nullptr)
	{
		return;
	}

	FNiagaraValidationFix& GoToValidationRulesLink = Result.Links.AddDefaulted_GetRef();
	GoToValidationRulesLink.Description = LOCTEXT("GoToValidationRulesFix", "Go To Validation Rules");
	TWeakObjectPtr<UNiagaraEffectType> WeakFXType = FXType;
	GoToValidationRulesLink.FixDelegate = FNiagaraValidationFixDelegate::CreateLambda([WeakFXType]
		{
			FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
			TWeakPtr<IAssetTypeActions> WeakAssetTypeActions = AssetToolsModule.Get().GetAssetTypeActionsForClass(UNiagaraEffectType::StaticClass());

			if (UNiagaraEffectType* FXType = WeakFXType.Get())
			{
				if (TSharedPtr<IAssetTypeActions> AssetTypeActions = WeakAssetTypeActions.Pin())
				{
					TArray<UObject*> AssetsToEdit;
					AssetsToEdit.Add(FXType);
					AssetTypeActions->OpenAssetEditor(AssetsToEdit);
					//TODO: Is there a way for us to auto navigate to and open up the validation rules inside FXType?
				}
			}
		});
}

FNiagaraValidationFix NiagaraValidation::MakeDisableGPUSimulationFix(FVersionedNiagaraEmitterWeakPtr WeakEmitterPtr)
{
	return FNiagaraValidationFix(
			LOCTEXT("GpuUsageInfoFix_SwitchToCput", "Set emitter to CPU"),
			FNiagaraValidationFixDelegate::CreateLambda(
				[WeakEmitterPtr]()
				{
					FVersionedNiagaraEmitter VersionedEmitter = WeakEmitterPtr.ResolveWeakPtr();
					if (FVersionedNiagaraEmitterData* VersionedEmitterData = VersionedEmitter.GetEmitterData())
					{
						const FScopedTransaction Transaction(LOCTEXT("SetCPUSim", "Set CPU Simulation"));

						VersionedEmitter.Emitter->Modify();
						VersionedEmitterData->SimTarget = ENiagaraSimTarget::CPUSim;

						FProperty* SimTargetProperty = FindFProperty<FProperty>(FVersionedNiagaraEmitterData::StaticStruct(), GET_MEMBER_NAME_CHECKED(FVersionedNiagaraEmitterData, SimTarget));
						FPropertyChangedEvent PropertyChangedEvent(SimTargetProperty);
						VersionedEmitter.Emitter->PostEditChangeVersionedProperty(PropertyChangedEvent, VersionedEmitter.Version);

						UNiagaraSystem::RequestCompileForEmitter(VersionedEmitter);
					}
				}
			)
		);
}

TArray<FNiagaraPlatformSetConflictInfo> NiagaraValidation::GatherPlatformSetConflicts(const FNiagaraPlatformSet* SetA, const FNiagaraPlatformSet* SetB)
{
	TArray<const FNiagaraPlatformSet*> PlatformSets = {SetA, SetB};
	TArray<FNiagaraPlatformSetConflictInfo> Conflicts;
	FNiagaraPlatformSet::GatherConflicts(PlatformSets, Conflicts);
	return MoveTemp(Conflicts);
}

FString NiagaraValidation::GetPlatformConflictsString(TConstArrayView<FNiagaraPlatformSetConflictInfo> ConflictInfos, int MaxPlatformsToShow)
{
	if (ConflictInfos.Num() > 0)
	{
		TSet<FName> ConflictPlatformNames;
		for (const FNiagaraPlatformSetConflictInfo& ConflictInfo : ConflictInfos)
		{
			for (const FNiagaraPlatformSetConflictEntry& ConflictEntry : ConflictInfo.Conflicts)
			{
				ConflictPlatformNames.Add(ConflictEntry.ProfileName);
			}
		}

		TStringBuilder<256> ConflictPlatformsString;
		int NumFounds = 0;
		for (FName PlatformName : ConflictPlatformNames)
		{
			if (NumFounds >= MaxPlatformsToShow)
			{
				ConflictPlatformsString.Append(TEXT(", ..."));
				break;
			}
			if (NumFounds != 0)
			{
				ConflictPlatformsString.Append(TEXT(", "));
			}
			++NumFounds;
			PlatformName.AppendString(ConflictPlatformsString);
		}
		return ConflictPlatformsString.ToString();
	}
	return FString();
}

FString NiagaraValidation::GetPlatformConflictsString(const FNiagaraPlatformSet& PlatformSetA, const FNiagaraPlatformSet& PlatformSetB, int MaxPlatformsToShow)
{
	TArray<const FNiagaraPlatformSet*, TInlineAllocator<2>> CheckSets;
	CheckSets.Add(&PlatformSetA);
	CheckSets.Add(&PlatformSetB);

	TArray<FNiagaraPlatformSetConflictInfo> ConflictInfos;
	FNiagaraPlatformSet::GatherConflicts(CheckSets, ConflictInfos);

	return GetPlatformConflictsString(ConflictInfos, MaxPlatformsToShow);
}

TSharedPtr<FNiagaraEmitterHandleViewModel> NiagaraValidation::GetEmitterViewModel(const FNiagaraValidationContext& Context, const UNiagaraEmitter* NiagaraEmitter)
{
	if (NiagaraEmitter == nullptr)
	{
		return nullptr;
	}

	const TSharedRef<FNiagaraEmitterHandleViewModel>* EmitterViewModel =
		Context.ViewModel->GetEmitterHandleViewModels().FindByPredicate(
			[NiagaraEmitter](const TSharedRef<FNiagaraEmitterHandleViewModel>& EmitterViewModelRef)
			{
				FNiagaraEmitterHandle* EmitterHandle = EmitterViewModelRef->GetEmitterHandle();
				return EmitterHandle && EmitterHandle->GetInstance().Emitter == NiagaraEmitter;
			}
		);

	if ( EmitterViewModel )
	{
		return *EmitterViewModel;
	}
	return nullptr;
}

TOptional<int32> NiagaraValidation::GetModuleStaticInt32Value(const UNiagaraStackModuleItem* Module, FName ParameterName)
{
	TArray<UNiagaraStackFunctionInput*> ModuleInputs;
	Module->GetParameterInputs(ModuleInputs);

	for (UNiagaraStackFunctionInput* Input : ModuleInputs)
	{
		if (Input->IsStaticParameter() && Input->GetInputParameterHandle().GetName() == ParameterName)
		{
			return TOptional<int32>(*(int32*)Input->GetLocalValueStruct()->GetStructMemory());
		}
	}
	return TOptional<int32>();
}

void NiagaraValidation::SetModuleStaticInt32Value(UNiagaraStackModuleItem* Module, FName ParameterName, int32 NewValue)
{
	TArray<UNiagaraStackFunctionInput*> ModuleInputs;
	Module->GetParameterInputs(ModuleInputs);

	for (UNiagaraStackFunctionInput* Input : ModuleInputs)
	{
		if (Input->IsStaticParameter() && Input->GetInputParameterHandle().GetName() == ParameterName)
		{
			TSharedRef<FStructOnScope> ValueStruct = MakeShared<FStructOnScope>(Input->GetLocalValueStruct()->GetStruct());
			*(int32*)ValueStruct->GetStructMemory() = NewValue;
			Input->SetLocalValue(ValueStruct);
		}
	}
}

bool NiagaraValidation::StructContainsUObjectProperty(UStruct* Struct)
{
	for (TFieldIterator<const FProperty> PropertyIt(Struct); PropertyIt; ++PropertyIt)
	{
		const FProperty* Property = *PropertyIt;
		if (const FArrayProperty* ArrayProperty = CastField<const FArrayProperty>(Property))
		{
			// If we are an array change the property to be the inner one to check for struct / object
			Property = ArrayProperty->Inner;
		}

		if (const FStructProperty* StructProperty = CastField<const FStructProperty>(Property))
		{
			if (StructProperty->Struct)
			{
				if (StructContainsUObjectProperty(StructProperty->Struct))
				{
					return true;
				}
			}
		}
		else if (CastField<const FWeakObjectProperty>(Property) || CastField<const FObjectProperty>(Property) || CastField<const FSoftObjectProperty>(Property))
		{
			return true;
		}
	}
	return false;
}

void UNiagaraValidationRule_NoWarmupTime::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& Results)  const
{
	UNiagaraSystem& System = Context.ViewModel->GetSystem();
	if (System.NeedsWarmup() == false)
	{
		return;
	}

	FNiagaraValidationResult& Result = Results.Emplace_GetRef(
		Severity,
		LOCTEXT("WarumupSummary", "Warmup is enabled and not allowed."),
		LOCTEXT("WarmupDescription", "Warmup is enabled on this system and it not allowed due to in game performance cost."),
		NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel())
	);

	Result.Fixes.Emplace(
		LOCTEXT("WarmupSetToZero", "Set Warmup Time to 0"),
		FNiagaraValidationFixDelegate::CreateLambda(
			[WeakSystem = MakeWeakObjectPtr(&System)]()
			{
				if (UNiagaraSystem* NiagaraSystem = WeakSystem.Get())
				{
					const FScopedTransaction Transaction(LOCTEXT("SetWarmupToZero", "Set Warmup Time to 0.0"));
					NiagaraSystem->Modify();
					NiagaraSystem->SetWarmupTime(0.0f);
				}
			}
		)
	);
}

void UNiagaraValidationRule_NoEvents::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults)  const
{
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : EmitterHandleViewModels)
	{
		FNiagaraEmitterHandle* EmitterHandle = EmitterHandleModel.Get().GetEmitterHandle();
		if (!EmitterHandle->GetIsEnabled())
		{
			continue;
		}

		FVersionedNiagaraEmitterData* EmitterData = EmitterHandleModel.Get().GetEmitterHandle()->GetEmitterData();
		if (!EmitterData || EmitterData->GetEventHandlers().Num() == 0)
		{
			continue;
		}

		TArray<FNiagaraPlatformSetConflictInfo> Conflicts = NiagaraValidation::GatherPlatformSetConflicts(&Platforms, &EmitterData->Platforms);
		if (Conflicts.Num() == 0)
		{
			continue;
		}
		
		const FString PlatformConflicts = NiagaraValidation::GetPlatformConflictsString(Conflicts);

		FNiagaraValidationResult& Result = OutResults.AddDefaulted_GetRef();
		Result.Severity = Severity;
		Result.SummaryText = LOCTEXT("NoEventsSummary", "Events are not allowed.");
		Result.Description = FText::Format(LOCTEXT("NoEventsDesc", "Events are not allowed on '{0}'."), FText::FromString(PlatformConflicts));
		Result.SourceObject = NiagaraValidation::GetStackEntry<UNiagaraStackEmitterPropertiesItem>(EmitterHandleModel.Get().GetEmitterStackViewModel());
	}
}

void UNiagaraValidationRule_FixedGPUBoundsSet::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& Results)  const
{
	// if the system has fixed bounds set then it overrides the emitter settings
	if (Context.ViewModel->GetSystem().bFixedBounds)
	{
		return;
	}

	// check that all the gpu emitters have fixed bounds set
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : EmitterHandleViewModels)
	{
		if (EmitterHandleModel->GetIsEnabled() == false)
		{
			continue;
		}

		FVersionedNiagaraEmitterData* EmitterData = EmitterHandleModel.Get().GetEmitterHandle()->GetEmitterData();
		if (EmitterData && EmitterData->SimTarget == ENiagaraSimTarget::GPUComputeSim && EmitterData->CalculateBoundsMode == ENiagaraEmitterCalculateBoundMode::Dynamic)
		{
			UNiagaraStackEmitterPropertiesItem* EmitterProperties = NiagaraValidation::GetStackEntry<UNiagaraStackEmitterPropertiesItem>(EmitterHandleModel.Get().GetEmitterStackViewModel());
			FNiagaraValidationResult Result(ENiagaraValidationSeverity::Error, LOCTEXT("GpuDynamicBoundsErrorSummary", "GPU emitters do not support dynamic bounds"), LOCTEXT("GpuDynamicBoundsErrorDescription", "Gpu emitter should either not be in dynamic mode or the system must have fixed bounds."), EmitterProperties);
			Results.Add(Result);
		}
	}
}

bool IsEnabledForMaxQualityLevel(FNiagaraPlatformSet Platforms, int32 MaxQualityLevel)
{
	for (int i = 0; i < MaxQualityLevel; i++)
	{
		if (Platforms.IsEnabledForQualityLevel(i))
		{
			return true;
		}
	}
	return false;
}

void UNiagaraValidationRule_EmitterCount::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	const int32 NumEmitterCountLimits = EmitterCountLimits.Num();
	if (NumEmitterCountLimits == 0)
	{
		return;
	}

	TArray<TArray<FNiagaraPlatformSetConflictInfo>, TInlineAllocator<8>> ConflictsPerLimit;
	TArray<int32, TInlineAllocator<8>> EmitterCountPerLimit;

	EmitterCountPerLimit.AddDefaulted(NumEmitterCountLimits);
	ConflictsPerLimit.AddDefaulted(NumEmitterCountLimits);

	UNiagaraSystem& System = Context.ViewModel->GetSystem();
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : EmitterHandleViewModels)
	{
		FNiagaraEmitterHandle* EmitterHandle = EmitterHandleModel.Get().GetEmitterHandle();
		if (!EmitterHandle->GetIsEnabled())
		{
			continue;
		}

		const FNiagaraPlatformSet* EmitterPlatformSet = EmitterHandle->GetPlatformSet();
		if (!EmitterPlatformSet)
		{
			continue;
		}

		const bool bIsStateful  = EmitterHandle->GetEmitterMode() == ENiagaraEmitterMode::Standard;
		const bool bIsStateless = EmitterHandle->GetEmitterMode() == ENiagaraEmitterMode::Stateless;

		for (int32 i=0; i < NumEmitterCountLimits; ++i)
		{
			if ((EmitterCountLimits[i].bIncludeStateful && bIsStateful) || (EmitterCountLimits[i].bIncludeStateless && bIsStateless))
			{
				const TArray<FNiagaraPlatformSetConflictInfo> Conflicts = NiagaraValidation::GatherPlatformSetConflicts(&EmitterCountLimits[i].Platforms, EmitterPlatformSet);
				if (Conflicts.Num() > 0)
				{
					ConflictsPerLimit[i].Append(Conflicts);
					++EmitterCountPerLimit[i];
				}
			}
		}
	}

	for (int32 i=0; i < NumEmitterCountLimits; ++i)
	{
		const int32 EmitterCountLimit = EmitterCountLimits[i].EmitterCountLimit;
		if (EmitterCountPerLimit[i] <= EmitterCountLimit)
		{
			continue;
		}

		const FString PlatformConflicts = NiagaraValidation::GetPlatformConflictsString(ConflictsPerLimit[i]);

		FText RuleName;
		if (EmitterCountLimits[i].RuleName.IsEmpty())
		{
			RuleName = LOCTEXT("EmitterCountLimitExceeded", "Emitter count limit exceeded");
		}
		else
		{
			RuleName = FText::Format(LOCTEXT("EmitterCountLimitExceededFmt", "Emitter count limit '{0}' exceeded"), FText::FromString(EmitterCountLimits[i].RuleName));
		}

		FNiagaraValidationResult& Result = OutResults.AddDefaulted_GetRef();
		Result.Severity = Severity;
		Result.SummaryText = FText::Format(LOCTEXT("EmitterCountLimit", "{0} {1}/{2}."), RuleName, EmitterCountPerLimit[i], EmitterCountLimit);
		Result.Description = FText::Format(LOCTEXT("EmitterCountLimitDesc", "{0} {1}/{2} for platforms '{3}' please reduce the emitter count to improve performance."), RuleName, EmitterCountPerLimit[i], EmitterCountLimit, FText::FromString(PlatformConflicts));
		Result.SourceObject = NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel());
	}
}

void UNiagaraValidationRule_RendererCount::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	const int32 NumRendererCountLimits = RendererCountLimits.Num();
	if (NumRendererCountLimits == 0)
	{
		return;
	}

	TArray<TArray<FNiagaraPlatformSetConflictInfo>, TInlineAllocator<8>> ConflictsPerLimit;
	TArray<int32, TInlineAllocator<8>> RendererCountPerLimit;

	RendererCountPerLimit.AddDefaulted(NumRendererCountLimits);
	ConflictsPerLimit.AddDefaulted(NumRendererCountLimits);

	UNiagaraSystem& System = Context.ViewModel->GetSystem();
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : EmitterHandleViewModels)
	{
		FNiagaraEmitterHandle* EmitterHandle = EmitterHandleModel.Get().GetEmitterHandle();
		if (!EmitterHandle->GetIsEnabled())
		{
			continue;
		}
		FVersionedNiagaraEmitterData* EmitterData = EmitterHandleModel.Get().GetEmitterHandle()->GetEmitterData();
		if (EmitterData == nullptr)
		{
			continue;
		}

		for (int32 i=0; i < NumRendererCountLimits; ++i)
		{
			if ( NiagaraValidation::GatherPlatformSetConflicts(&RendererCountLimits[i].Platforms, &EmitterData->Platforms).Num() == 0 )
			{
				continue;
			}

			EmitterData->ForEachRenderer(
				[this, i, &ConflictsPerLimit, &RendererCountPerLimit, &EmitterData](UNiagaraRendererProperties* RendererProperties)
				{
					if (RendererProperties->GetIsEnabled())
					{
						TArray<FNiagaraPlatformSetConflictInfo> Conflicts = NiagaraValidation::GatherPlatformSetConflicts(&RendererCountLimits[i].Platforms, &EmitterData->Platforms);
						if (Conflicts.Num() > 0)
						{
							ConflictsPerLimit[i].Append(Conflicts);
							++RendererCountPerLimit[i];
						}
					}
				}
			);
		}
	}

	for (int32 i = 0; i < NumRendererCountLimits; ++i)
	{
		const int32 RendererCountLimit = RendererCountLimits[i].RendererCountLimit;
		if (RendererCountPerLimit[i] <= RendererCountLimit)
		{
			continue;
		}

		const FString PlatformConflicts = NiagaraValidation::GetPlatformConflictsString(ConflictsPerLimit[i]);

		FText RuleName;
		if (RendererCountLimits[i].RuleName.IsEmpty())
		{
			RuleName = LOCTEXT("RendererCountLimitExceeded", "Renderer count limit exceeded");
		}
		else
		{
			RuleName = FText::Format(LOCTEXT("RendererCountLimitExceededFmt", "Renderer count limit '{0}' exceeded"), FText::FromString(RendererCountLimits[i].RuleName));
		}

		FNiagaraValidationResult& Result = OutResults.AddDefaulted_GetRef();
		Result.Severity = Severity;
		Result.SummaryText = FText::Format(LOCTEXT("RendererCountLimit", "{0} {1}/{2}."), RuleName, RendererCountPerLimit[i], RendererCountLimit);
		Result.Description = FText::Format(LOCTEXT("RendererCountLimitDesc", "{0} {1}/{2} for platforms '{3}' please reduce the renderer count to improve performance."), RuleName, RendererCountPerLimit[i], RendererCountLimit, FText::FromString(PlatformConflicts));
		Result.SourceObject = NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel());
	}
}

void UNiagaraValidationRule_BannedRenderers::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& Results)  const
{
	UNiagaraSystem& System = Context.ViewModel->GetSystem();
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : EmitterHandleViewModels)
	{
		if ( EmitterHandleModel->GetIsEnabled() == false)
		{
			continue;
		}

		FVersionedNiagaraEmitterData* EmitterData = EmitterHandleModel.Get().GetEmitterHandle()->GetEmitterData();
		if (EmitterData == nullptr)
		{
			continue;
		}

		EmitterData->ForEachRenderer([&Results, EmitterHandleModel, this, &System](UNiagaraRendererProperties* RendererProperties)
		{
			if (RendererProperties->GetIsEnabled() && BannedRenderers.Contains(RendererProperties->GetClass()))
			{
				TArray<FNiagaraPlatformSetConflictInfo> Conflicts = NiagaraValidation::GatherPlatformSetConflicts(&Platforms, &RendererProperties->Platforms);
				if (Conflicts.Num() > 0)
				{
					if ( UNiagaraStackRendererItem* StackItem = NiagaraValidation::GetRendererStackItem(EmitterHandleModel.Get().GetEmitterStackViewModel(), RendererProperties) )
					{
						FNiagaraValidationResult& Result = Results.AddDefaulted_GetRef();
						
						Result.Severity = Severity;
						Result.SummaryText = LOCTEXT("BannedRenderSummary", "Banned renderers used.");
						Result.Description = LOCTEXT("BannedRenderDescription", "Please ensure only allowed renderers are used for each platform according to the validation rules in the System's Effect Type.");
						Result.SourceObject = StackItem;
						
						NiagaraValidation::AddGoToFXTypeLink(Result, System.GetEffectType());

						//Add autofix to disable the module
						FNiagaraValidationFix& DisableRendererFix = Result.Fixes.AddDefaulted_GetRef();
						DisableRendererFix.Description = LOCTEXT("DisableBannedRendererFix", "Disable Banned Renderer");
						TWeakObjectPtr<UNiagaraStackRendererItem> WeakRendererItem = StackItem;
						DisableRendererFix.FixDelegate = FNiagaraValidationFixDelegate::CreateLambda(
							[WeakRendererItem]()
							{
								if (UNiagaraStackRendererItem* RendererItem = WeakRendererItem.Get())
								{
									RendererItem->SetIsEnabled(false);
								}
							}
						);
					}
				}
			}
		});
	}
} 

void UNiagaraValidationRule_Lightweight::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	UNiagaraSystem& System = Context.ViewModel->GetSystem();
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : EmitterHandleViewModels)
	{
		FNiagaraEmitterHandle* EmitterHandle = EmitterHandleModel->GetEmitterHandle();
		UNiagaraStatelessEmitter* StatelessEmitter = EmitterHandle && EmitterHandle->GetEmitterMode() == ENiagaraEmitterMode::Stateless ? EmitterHandle->GetStatelessEmitter() : nullptr;
		if (StatelessEmitter == nullptr)
		{
			continue;
		}

		TArray<FNiagaraPlatformSetConflictInfo> Conflicts = NiagaraValidation::GatherPlatformSetConflicts(&Platforms, &StatelessEmitter->GetPlatformSet());
		if (Conflicts.Num() == 0)
		{
			continue;
		}

		if (UsedWithEmitter.IsSet())
		{
			OutResults.Emplace(
				UsedWithEmitter.GetValue(),
				LOCTEXT("StatelessNotAllowed", "Lightweight emitter is being used."),
				FText::Format(LOCTEXT("StatelessNotAllowedDesc", "Lightweight emitter {0} is not allowed, please disable or remove."), FText::FromName(StatelessEmitter->GetFName())),
				NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel())
			);
		}

		if (UsingExperimentalModule.IsSet())
		{
			for (const UNiagaraStatelessModule* StatelessModule : StatelessEmitter->GetModules())
			{
				if (!StatelessModule || !StatelessModule->IsModuleEnabled())
				{
					continue;
				}

				bool bIsExperimental = false;
				bool bIsEarlyAccess = false;
				FString MostDerivedDevelopmentClassName;
				FObjectEditorUtils::GetClassDevelopmentStatus(StatelessModule->GetClass(), bIsExperimental, bIsEarlyAccess, MostDerivedDevelopmentClassName);
				if (bIsExperimental || bIsEarlyAccess)
				{
					OutResults.Emplace(
						UsingExperimentalModule.GetValue(),
						LOCTEXT("StatelessModuleNotAllowed", "Experimental lightweight modules are being used."),
						FText::Format(LOCTEXT("StatelessModuleNotAllowedDesc", "Experimental lightweight module {0} is not allowed, please disable or remove."), StatelessModule->GetClass()->GetDisplayNameText()),
						NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel())
					);
				}
			}
		}
	}
}

void UNiagaraValidationRule_BannedModules::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& Results)  const
{
	UNiagaraSystem& System = Context.ViewModel->GetSystem();

	TArray<UNiagaraStackModuleItem*> StackModuleItems =	NiagaraValidation::GetAllStackEntriesInSystem<UNiagaraStackModuleItem>(Context.ViewModel);

	for (UNiagaraStackModuleItem* Item : StackModuleItems)
	{
		if (!Item || !Item->GetIsEnabled())
		{
			continue;
		}

		UNiagaraNodeFunctionCall& FuncCall = Item->GetModuleNode();
		for (UNiagaraScript* BannedModule : BannedModules)
		{
			if (BannedModule != FuncCall.FunctionScript)
			{
				continue;
			}

			FVersionedNiagaraEmitterData* EmitterData = Item->GetEmitterViewModel().IsValid() ? Item->GetEmitterViewModel()->GetEmitter().GetEmitterData() : nullptr;
			if ( EmitterData )
			{
				bool bApplyBan =
					(bBanOnCpu && EmitterData->SimTarget == ENiagaraSimTarget::CPUSim) ||
					(bBanOnGpu && EmitterData->SimTarget == ENiagaraSimTarget::GPUComputeSim);

				//If we're on an emitter, this emitter may be culled on the platforms the rule applies to.
				const TArray<FNiagaraPlatformSetConflictInfo> Conflicts = NiagaraValidation::GatherPlatformSetConflicts(&Platforms, &EmitterData->Platforms);
				bApplyBan &= Conflicts.Num() > 0;
				if (!bApplyBan)
				{
					continue;
				}
			}
			else if (!bBanOnCpu)
			{
				// System & Emitter scripts only run on the CPU
				continue;
			}

			const FTextFormat Format(LOCTEXT("BannedModuleFormat", "Module {0} is banned on some currently enabled platforms"));
			const FText WarningMessage = FText::Format(Format, FText::FromString(FuncCall.FunctionScript->GetName()));

			FNiagaraValidationResult& Result = Results.AddDefaulted_GetRef();
			Result.Severity = Severity;
			Result.SummaryText = WarningMessage;
			Result.Description = LOCTEXT("BanndeModulesDescription", "Check this module against the Effect Type's Banned Modules validators");
			Result.SourceObject = Item;

			NiagaraValidation::AddGoToFXTypeLink(Result, System.GetEffectType());

			//Add autofix to disable the module
			FNiagaraValidationFix& DisableModuleFix = Result.Fixes.AddDefaulted_GetRef();
			DisableModuleFix.Description = LOCTEXT("DisableBannedModuleFix", "Disable Banned Module");					
			TWeakObjectPtr<UNiagaraStackModuleItem> WeakModuleItem = Item;
			DisableModuleFix.FixDelegate = FNiagaraValidationFixDelegate::CreateLambda([WeakModuleItem]()
			{
				if (UNiagaraStackModuleItem* ModuleItem = WeakModuleItem.Get())
				{
					ModuleItem->SetEnabled(false);
				}
			});
		}
	}
}

void UNiagaraValidationRule_BannedDataInterfaces::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& Results)  const
{
	UNiagaraSystem* NiagaraSystem = &Context.ViewModel->GetSystem();

	FNiagaraDataInterfaceUtilities::ForEachDataInterface(
		NiagaraSystem,
		[&](const FNiagaraDataInterfaceUtilities::FDataInterfaceUsageContext& UsageContext) -> bool
		{
			UClass* DIClass = UsageContext.DataInterface->GetClass();
			if (BannedDataInterfaces.Contains(DIClass) == false)
			{
				return true;
			}

			static const FText WarningFormat(LOCTEXT("BannedDataInteraceFormatWarn", "DataInterface '{0}' is banned on currently enabled platforms"));
			static const FText SystemDescFormat(LOCTEXT("BannedDataInteraceSystemFormatDesc", "DataInterface '{0} - {1}' is banned on currently enabled platforms"));
			static const FText EmitterDescFormat(LOCTEXT("BannedDataInteraceEmitterFormatDesc", "DataInterface '{0} - {1}' is banned on currently enabled platforms '{2}'"));

			UObject* WarningObject = nullptr;
			if (const UNiagaraEmitter* NiagaraEmitter = Cast<UNiagaraEmitter>(UsageContext.OwnerObject))
			{
				const TSharedPtr<FNiagaraEmitterHandleViewModel> EmitterViewModel = NiagaraValidation::GetEmitterViewModel(Context, NiagaraEmitter);
				if (EmitterViewModel == nullptr)
				{
					return true;
				}

				const FVersionedNiagaraEmitterData* EmitterData = EmitterViewModel->GetEmitterHandle()->GetEmitterData();
				if (EmitterData == nullptr)
				{
					return true;
				}

				const bool bIsBanEnabled =
					((EmitterData->SimTarget == ENiagaraSimTarget::CPUSim) && bBanOnCpu) ||
					((EmitterData->SimTarget == ENiagaraSimTarget::GPUComputeSim) && bBanOnGpu);

				if (bIsBanEnabled)
				{
					FString PlatformConflictsString = NiagaraValidation::GetPlatformConflictsString(Platforms, EmitterData->Platforms);
					if (PlatformConflictsString.IsEmpty() == false)
					{
						Results.Emplace(
							Severity,
							FText::Format(WarningFormat, FText::FromName(UsageContext.Variable.GetName())),
							FText::Format(EmitterDescFormat, FText::FromName(UsageContext.Variable.GetName()), FText::FromName(DIClass->GetFName()), FText::FromString(PlatformConflictsString)),
							NiagaraValidation::GetStackEntry<UNiagaraStackEmitterPropertiesItem>(EmitterViewModel->GetEmitterStackViewModel())
						);
					}
				}
			}
			else if (const UNiagaraSystem* NiagaraSystem = Cast<const UNiagaraSystem>(UsageContext.OwnerObject))
			{
				if (bBanOnCpu == true)
				{
					Results.Emplace(
						Severity,
						FText::Format(WarningFormat, FText::FromName(UsageContext.Variable.GetName())),
						FText::Format(SystemDescFormat, FText::FromName(UsageContext.Variable.GetName()), FText::FromName(DIClass->GetFName())),
						NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel())
					);
				}
			}

			return true;
		}
	);
}

template<typename TRendererType>
FNiagaraValidationResult* NiagaraRendererCheckSortingEnabled(const TSharedRef<FNiagaraEmitterHandleViewModel>& EmitterHandleModel, UNiagaraRendererProperties* InProperties, TArray<FNiagaraValidationResult>& Results, ENiagaraValidationSeverity Severity)
{
	TRendererType* Properties = Cast<TRendererType>(InProperties);
	if (!Properties || !Properties->GetIsEnabled() || Properties->SortMode == ENiagaraSortMode::None)
	{
		return nullptr;
	}

	UNiagaraStackRendererItem* StackItem = NiagaraValidation::GetRendererStackItem(EmitterHandleModel.Get().GetEmitterStackViewModel(), Properties);
	if (StackItem == nullptr)
	{
		return nullptr;
	}

	FNiagaraValidationResult& Result = Results.AddDefaulted_GetRef();
	Result.SummaryText = LOCTEXT("RendererSortingEnabled", "Sorting is enabled on the renderer.");
	Result.Description = LOCTEXT("RendererSortingEnabledDesc", "Sorting is enabled on the renderer, this costs performance consider if it can be disabled or not.");
	Result.Severity = Severity;
	Result.SourceObject = StackItem;
	Result.Fixes.Emplace(
		LOCTEXT("DisableSortingFix", "Disable sorting on the renderer"),
		FNiagaraValidationFixDelegate::CreateLambda(
			[WeakRenderer=MakeWeakObjectPtr(Properties)]()
			{
				if (WeakRenderer.IsValid())
				{
					const FScopedTransaction Transaction(LOCTEXT("DisableSorting", "Disable Sorting"));
					WeakRenderer.Get()->Modify();
					WeakRenderer.Get()->SortMode = ENiagaraSortMode::None;
				}
			}
		)
	);
	return &Result;
}

void UNiagaraValidationRule_RendererSortingEnabled::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& Results)  const
{
	UNiagaraSystem& System = Context.ViewModel->GetSystem();
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : EmitterHandleViewModels)
	{
		if (EmitterHandleModel->GetIsEnabled() == false)
		{
			continue;
		}

		FVersionedNiagaraEmitterData* EmitterData = EmitterHandleModel.Get().GetEmitterHandle()->GetEmitterData();
		if (!EmitterData)
		{
			continue;
		}

		const FString PlatformConflictsString = NiagaraValidation::GetPlatformConflictsString(Platforms, EmitterData->Platforms);
		if (PlatformConflictsString.IsEmpty())
		{
			continue;
		}

		EmitterData->ForEachRenderer(
			[&Results, EmitterHandleModel, this, &System](UNiagaraRendererProperties* RendererProperties)
			{
				if ( NiagaraRendererCheckSortingEnabled<UNiagaraSpriteRendererProperties>(EmitterHandleModel, RendererProperties, Results, Severity) )
				{
					return;
				}

				if ( NiagaraRendererCheckSortingEnabled<UNiagaraMeshRendererProperties>(EmitterHandleModel, RendererProperties, Results, Severity) )
				{
					return;
				}
			}
		);
	}
}

void UNiagaraValidationRule_GpuUsage::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	UNiagaraSystem& System = Context.ViewModel->GetSystem();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : Context.ViewModel->GetEmitterHandleViewModels())
	{
		FNiagaraEmitterHandle* EmitterHandle = EmitterHandleModel.Get().GetEmitterHandle();
		if (!EmitterHandle || EmitterHandle->GetIsEnabled() == false)
		{
			continue;
		}

		FVersionedNiagaraEmitterData* EmitterData = EmitterHandle->GetEmitterData();
		if (!EmitterData || EmitterData->SimTarget != ENiagaraSimTarget::GPUComputeSim)
		{
			continue;
		}

		const FString PlatformConflictsString = NiagaraValidation::GetPlatformConflictsString(Platforms, EmitterData->Platforms);
		if (PlatformConflictsString.IsEmpty())
		{
			continue;
		}

		FNiagaraValidationResult& ValidationResult = OutResults.Emplace_GetRef(
			Severity,
			LOCTEXT("GpuUsageInfo", "GPU compute may not be available."),
			FText::Format(LOCTEXT("GpuUsageInfoDetails", "GPU compute may not be enabled on platforms '{0}' consider making a fallback CPU emitter."), FText::FromString(PlatformConflictsString)),
			NiagaraValidation::GetStackEntry<UNiagaraStackEmitterPropertiesItem>(EmitterHandleModel->GetEmitterStackViewModel())
		);
		
		ValidationResult.Fixes.Emplace(
			FText::Format(LOCTEXT("GpuUsageInfoFix_DisablePlatforms", "Disable emitter on '{0}'."), FText::FromString(PlatformConflictsString)),
			FNiagaraValidationFixDelegate::CreateLambda(
				[WeakEmitterPtr=EmitterHandle->GetInstance().ToWeakPtr(), PlatformsToDisable=Platforms]()
				{
					FVersionedNiagaraEmitter VersionedEmitter = WeakEmitterPtr.ResolveWeakPtr();
					if (FVersionedNiagaraEmitterData* VersionedEmitterData = VersionedEmitter.GetEmitterData())
					{
						TArray<FNiagaraPlatformSetConflictInfo> ConflictInfos;
						FNiagaraPlatformSet::GatherConflicts({&VersionedEmitterData->Platforms, &PlatformsToDisable}, ConflictInfos);

						for (const FNiagaraPlatformSetConflictInfo& ConflictInfo : ConflictInfos)
						{
							for (const FNiagaraPlatformSetConflictEntry& ConflictEntry : ConflictInfo.Conflicts)
							{
								UDeviceProfile* DeviceProfile = UDeviceProfileManager::Get().FindProfile(ConflictEntry.ProfileName.ToString());
								for (int32 iQualityLevel=0; iQualityLevel < 32; ++iQualityLevel)
								{
									if ( (ConflictEntry.QualityLevelMask & (1 << iQualityLevel)) != 0 )
									{
										VersionedEmitterData->Platforms.SetDeviceProfileState(DeviceProfile, iQualityLevel, ENiagaraPlatformSelectionState::Disabled);
									}
								}
							}
						}
					}
				}
			)
		);
			
		ValidationResult.Fixes.Emplace(
			NiagaraValidation::MakeDisableGPUSimulationFix(EmitterHandle->GetInstance().ToWeakPtr())
		);
	}
}

void UNiagaraValidationRule_RibbonRenderer::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& Results)  const
{
	UNiagaraSystem& System = Context.ViewModel->GetSystem();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : Context.ViewModel->GetEmitterHandleViewModels())
	{
		if (EmitterHandleModel->GetIsEnabled() == false)
		{
			continue;
		}

		FNiagaraEmitterHandle* EmitterHandle = EmitterHandleModel.Get().GetEmitterHandle();
		FVersionedNiagaraEmitterData* EmitterData = EmitterHandle->GetEmitterData();
		if (EmitterData == nullptr)
		{
			continue;
		}

		if (NiagaraValidation::GetPlatformConflictsString(Platforms, EmitterData->Platforms).IsEmpty())
		{
			continue;
		}

		EmitterData->ForEachRenderer(
			[this, &Context, &Results, &EmitterData, &EmitterHandleModel, EmitterHandle](UNiagaraRendererProperties* RendererProperties)
			{
				UNiagaraRibbonRendererProperties* RibbonRenderer = Cast<UNiagaraRibbonRendererProperties>(RendererProperties);
				UNiagaraStackRendererItem* StackItem = NiagaraValidation::GetRendererStackItem(EmitterHandleModel.Get().GetEmitterStackViewModel(), RendererProperties);
				if (!RibbonRenderer || !StackItem)
				{
					return;
				}

				const FString PlatformConflictsString = NiagaraValidation::GetPlatformConflictsString(Platforms, RendererProperties->Platforms);
				if (PlatformConflictsString.IsEmpty())
				{
					return;
				}

				if (bFailIfUsedByGPUSimulation && EmitterData->SimTarget == ENiagaraSimTarget::GPUComputeSim)
				{
					FNiagaraValidationResult& ValidationResult = Results.Emplace_GetRef(
						Severity,
						LOCTEXT("RibbonRenderer_GpuSimulationError", "Ribbon Renderer is used with GPU simulation"),
						FText::Format(LOCTEXT("RibbonRenderer_GpuSimulationErrorDetails", "Ribbon Renderer is used with GPU simulation and may not function as expected on '{0}'."), FText::FromString(PlatformConflictsString)),
						StackItem
					);

					ValidationResult.Fixes.Emplace(
						NiagaraValidation::MakeDisableGPUSimulationFix(EmitterHandle->GetInstance().ToWeakPtr())
					);
				}

				if (bFailIfUsedByGPUInit && EmitterData->SimTarget != ENiagaraSimTarget::GPUComputeSim && RibbonRenderer->bUseGPUInit)
				{
					FNiagaraValidationResult& ValidationResult = Results.Emplace_GetRef(
						Severity,
						LOCTEXT("RibbonRenderer_GpuInitError", "Ribbon Renderer is used with GPU init"),
						FText::Format(LOCTEXT("RibbonRenderer_GpuInitErrorDetails", "Ribbon Renderer is used with GPU init and may not function as expected on '{0}'."), FText::FromString(PlatformConflictsString)),
						StackItem
					);

					ValidationResult.Fixes.Emplace(
						LOCTEXT("RibbonRenderer_GpuInitErrorFix", "Disable GPU init"),
						FNiagaraValidationFixDelegate::CreateLambda(
							[WeakRibbonRenderer=MakeWeakObjectPtr(RibbonRenderer)]()
							{
								if (WeakRibbonRenderer.IsValid())
								{
									const FScopedTransaction Transaction(LOCTEXT("RibbonRenderer_GpuInitErrorApplyFix", "Disable GPU Init"));
									WeakRibbonRenderer.Get()->Modify();
									WeakRibbonRenderer.Get()->bUseGPUInit = false;
									
									FProperty* Property = FindFProperty<FProperty>(UNiagaraRibbonRendererProperties::StaticClass(), GET_MEMBER_NAME_CHECKED(UNiagaraRibbonRendererProperties, bUseGPUInit));
									FPropertyChangedEvent PropertyChangedEvent(Property);
									WeakRibbonRenderer.Get()->PostEditChangeProperty(PropertyChangedEvent);
								}
							}
						)
					);
				}
			}
		);
	}
}

void UNiagaraValidationRule_InvalidEffectType::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& Results)  const
{
	UNiagaraStackSystemPropertiesItem* SystemProperties = NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel());
	FNiagaraValidationResult Result(ENiagaraValidationSeverity::Error, LOCTEXT("InvalidEffectSummary", "Invalid Effect Type"), LOCTEXT("InvalidEffectDescription", "The effect type on this system was marked as invalid for production content and should only be used as placeholder."), SystemProperties);
	Results.Add(Result);
}

void UNiagaraValidationRule_HasEffectType::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	const UNiagaraSettings* Settings = GetDefault<UNiagaraSettings>();
	UNiagaraSystem* System = &Context.ViewModel->GetSystem();
	
	if(System->GetEffectType() == nullptr)
	{
		UNiagaraStackSystemPropertiesItem* SystemProperties = NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel());

		FNiagaraValidationResult Result(
			Severity,
			LOCTEXT("SystemNotUsingEffectTypeIssue", "No Effect Type Specified"),
			LOCTEXT("SystemNotUsingEffectTypeIssueLong", "This system does not have an Effect Type assigned."),
			SystemProperties);

		if(Settings->GetDefaultEffectType() != nullptr)
		{
			TWeakObjectPtr<UNiagaraSystem> SystemWeak = System;
			TWeakObjectPtr<UNiagaraEffectType> DefaultEffectTypeWeak = Settings->GetDefaultEffectType();
			
			FNiagaraValidationFix& Fix = Result.Fixes.AddDefaulted_GetRef();
			Fix.Description = LOCTEXT("SwitchToDefaultEffectType", "Switch to the default effect type for this project.");
			Fix.FixDelegate = FNiagaraValidationFixDelegate::CreateLambda([SystemWeak, DefaultEffectTypeWeak]()
			{
				if (SystemWeak.IsValid() && DefaultEffectTypeWeak.IsValid())
				{
					SystemWeak->SetEffectType(DefaultEffectTypeWeak.Get()); 
				}
			});
		}

		OutResults.Add(Result);
	}
}

void UDEPRECATED_NiagaraValidationRule_CheckDeprecatedEmitters::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	// TODO(ME) Removed validity check before we delete the class
}

void UNiagaraValidationRule_LWC::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& Results)  const
{
	const UNiagaraSettings* Settings = GetDefault<UNiagaraSettings>();
	UNiagaraSystem& System = Context.ViewModel->GetSystem();
	if (!System.SupportsLargeWorldCoordinates())
	{
		return;
	}

	// gather all the modules in the system, excluding localspace emitters
	TArray<UNiagaraStackModuleItem*> AllModules;
	AllModules.Append(NiagaraValidation::GetStackEntries<UNiagaraStackModuleItem>(Context.ViewModel->GetSystemStackViewModel()));
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : EmitterHandleViewModels)
	{
		const FVersionedNiagaraEmitterData* EmitterData = EmitterHandleModel->GetEmitterHandle()->GetEmitterData();
		if (EmitterHandleModel->GetIsEnabled() && EmitterData && EmitterData->bLocalSpace == false)
		{
			AllModules.Append(NiagaraValidation::GetStackEntries<UNiagaraStackModuleItem>(EmitterHandleModel.Get().GetEmitterStackViewModel()));
		}
	}

	for (UNiagaraStackModuleItem* Module : AllModules)
	{
		TArray<UNiagaraStackFunctionInput*> StackInputs;
		Module->GetParameterInputs(StackInputs);
		
		for (UNiagaraStackFunctionInput* Input : StackInputs)
		{
			if (Input->GetInputType() == FNiagaraTypeDefinition::GetPositionDef())
			{
				// check if any position inputs are set locally to absolute values
				if (Input->GetValueMode() == UNiagaraStackFunctionInput::EValueMode::Local)
				{
					FNiagaraValidationResult Result(ENiagaraValidationSeverity::Warning, FText::Format(LOCTEXT("LocalPosInputSummary", "Input '{0}' set to absolute value"), Input->GetDisplayName()), LOCTEXT("LocalPosInputDescription", "Position attributes should never be set to an absolute values, because they will be offset when using large world coordinates.\nInstead, set them relative to a known position like Engine.Owner.Position."), Input);
					Results.Add(Result);
				}

				// check if the linked dynamic input script outputs a vector
				if (Input->GetValueMode() == UNiagaraStackFunctionInput::EValueMode::Dynamic && Input->GetDynamicInputNode() && Settings->bEnforceStrictStackTypes)
				{
					if (UNiagaraScriptSource* DynamicInputSource = Cast<UNiagaraScriptSource>(Input->GetDynamicInputNode()->GetFunctionScriptSource()))
					{
						TArray<FNiagaraVariable> OutNodes;
						DynamicInputSource->NodeGraph->GetOutputNodeVariables(OutNodes);
						for (const FNiagaraVariable& OutVariable : OutNodes)
						{
							if (OutVariable.GetType() == FNiagaraTypeDefinition::GetVec3Def())
							{
								FTextFormat DescriptionFormat = LOCTEXT("VecDILinkedToPosInputDescription", "The position input {0} is linked to a dynamic input that outputs a vector.\nPlease use a dynamic input that outputs a position instead or explicitly convert the vector to a position type.");
								FNiagaraValidationResult Result(ENiagaraValidationSeverity::Warning, LOCTEXT("VecDILinkedToPosInputSummary", "Position input is linked to a vector output"), FText::Format(DescriptionFormat, Input->GetDisplayName()), Input);
								Results.Add(Result);
							}
						}
					}
				}

				// check if the linked input variable is a vector
				if ((Input->GetValueMode() == UNiagaraStackFunctionInput::EValueMode::Linked ||
					Input->GetValueMode() == UNiagaraStackFunctionInput::EValueMode::LinkedShared) && Settings->bEnforceStrictStackTypes)
				{
					FNiagaraVariable VectorVar(FNiagaraTypeDefinition::GetVec3Def(), Input->GetLinkedParameterValue().GetName());
					const UNiagaraGraph* NiagaraGraph = Input->GetInputFunctionCallNode().GetNiagaraGraph();

					// we check if metadata for a vector attribute with the linked name exists in the emitter/system script graph. Not 100% correct, but it needs to be fast and a few false negatives are acceptable.
					if (NiagaraGraph && NiagaraGraph->GetMetaData(VectorVar).IsSet())
					{
						FNiagaraValidationResult Result(ENiagaraValidationSeverity::Warning, FText::Format(LOCTEXT("PositionLinkedVectorSummary", "Input '{0}' is linked to a vector attribute"), Input->GetDisplayName()), LOCTEXT("PositionLinkedVectorDescription", "Position types should only be linked to position attributes. In this case, it is linked to a vector attribute and the implicit conversion can cause problems with large world coordinates."), Input);
						Results.Add(Result);
					}
				}
			}
		}
	}
}

void UNiagaraValidationRule_NoOpaqueRenderMaterial::CheckValidity(const FNiagaraValidationContext& Context,	TArray<FNiagaraValidationResult>& Results) const
{
	// check that we are called from a valid module
	UNiagaraStackModuleItem* SourceModule = Cast<UNiagaraStackModuleItem>(Context.Source);
	if (SourceModule && SourceModule->GetIsEnabled() && SourceModule->GetEmitterViewModel())
	{
		static const FName NAME_GPUCollisionType("GPU Collision Type");
		static const FName NAME_ZDepthQueryType("Z Depth Query Type");
		
		// search for the right emitter view model
		for (const TSharedRef<FNiagaraEmitterHandleViewModel>& EmitterHandleModel : Context.ViewModel->GetEmitterHandleViewModels())
		{
			FVersionedNiagaraEmitterData* EmitterData = EmitterHandleModel->GetEmitterHandle()->GetEmitterData();
			if (EmitterHandleModel->GetIsEnabled() && EmitterData && EmitterData->SimTarget == ENiagaraSimTarget::GPUComputeSim && EmitterHandleModel->GetEmitterViewModel() == SourceModule->GetEmitterViewModel())
			{
				// Note: for these BP driven enums we can't compare the values
				TOptional<int32> GPUCollisionType = NiagaraValidation::GetModuleStaticInt32Value(SourceModule, NAME_GPUCollisionType);
				if (!GPUCollisionType.IsSet() || GPUCollisionType.GetValue() != 0)
				{
					continue;
				}
				TOptional<int32> ZDepthQueryType = NiagaraValidation::GetModuleStaticInt32Value(SourceModule, NAME_ZDepthQueryType);
				if (!ZDepthQueryType.IsSet() || ZDepthQueryType.GetValue() != 0)
				{
					continue;
				}

				// check the renderers
				TArray<UNiagaraStackRendererItem*> RendererItems = NiagaraValidation::GetStackEntries<UNiagaraStackRendererItem>(EmitterHandleModel->GetEmitterStackViewModel());
				for (UNiagaraStackRendererItem* Renderer : RendererItems)
				{
					if (UNiagaraRendererProperties* RendererProperties = Renderer->GetRendererProperties())
					{
						TArray<UMaterialInterface*> OutMaterials;
						RendererProperties->GetUsedMaterials(nullptr, OutMaterials);
						for (UMaterialInterface* Material : OutMaterials)
						{
							if (!Material)
							{
								continue;
							}
							
							if (IsOpaqueOrMaskedBlendMode(*Material))
							{
								FText Description = LOCTEXT("NoOpaqueRenderMaterialDescription", "This renderer uses a material with a masked or opaque blend mode, which writes to the depth buffer.\nThis will cause conflicts when the collision module also uses depth buffer collisions.");
								FNiagaraValidationResult Result(ENiagaraValidationSeverity::Warning, FText::Format(LOCTEXT("NoOpaqueRenderMaterialSummary", "Renderer '{0}' has an opaque material"), Renderer->GetDisplayName()), Description, Renderer);
								
								//Add autofix to switch to distance field collisions if possible
								static const auto* CVarGenerateMeshDistanceFields = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.GenerateMeshDistanceFields"));
								if (CVarGenerateMeshDistanceFields != nullptr && CVarGenerateMeshDistanceFields->GetValueOnGameThread() > 0)
								{
									FNiagaraValidationFix& DisableRendererFix = Result.Fixes.AddDefaulted_GetRef();
									DisableRendererFix.Description = LOCTEXT("SwitchCollisionFix", "Change collision type to distance fields");
									TWeakObjectPtr<UNiagaraStackModuleItem> WeakSourceModule = SourceModule;
								
									DisableRendererFix.FixDelegate = FNiagaraValidationFixDelegate::CreateLambda(
										[WeakSourceModule]()
										{
											if (UNiagaraStackModuleItem* CollisionModule = WeakSourceModule.Get())
											{
												NiagaraValidation::SetModuleStaticInt32Value(CollisionModule, NAME_GPUCollisionType, 1);
											}
										});
								}
								Results.Add(Result);
							}
						}
					}
				}
			}
		}
	}
}

void UNiagaraValidationRule_NoFixedDeltaTime::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	// check to see if we're called from a module or the effect type
	if (UNiagaraStackModuleItem* SourceModule = Cast<UNiagaraStackModuleItem>(Context.Source))
	{
		if (SourceModule->GetIsEnabled())
		{
			UNiagaraSystem& System = SourceModule->GetSystemViewModel()->GetSystem();
			if (System.HasFixedTickDelta())
			{
				OutResults.Emplace(
					ENiagaraValidationSeverity::Warning,
					LOCTEXT("NoFixedDeltaTimeModule", "Module does not support fixed tick delta time"),
					LOCTEXT("NoFixedDeltaTimeModuleDetailed", "This system uses a fixed tick delta time, which means it might tick multiple times per frame or might skip ticks depending on the global tick rate.\nModules that depend on external assets such as render targets or collision data will NOT work correctly when their tick is different from the engine tick.\nConsider disabling the fixed tick delta time."),
					SourceModule
				);
			}
		}
	}
	else
	{
		UNiagaraSystem& System = Context.ViewModel->GetSystem();
		if (System.HasFixedTickDelta())
		{
			OutResults.Emplace(
				ENiagaraValidationSeverity::Error,
				LOCTEXT("NoFixedDeltaTime", "Effect type does not allow fixed tick delta time"),
				LOCTEXT("NoFixedDeltaTimeDetailed", "This system uses a fixed tick delta time, which means it might tick multiple times per frame or might skip ticks depending on the global tick rate.\nThe selected effect type does not allow fixed tick delta times."),
				NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel())
			);
		}
	}
}

void UNiagaraValidationRule_SimulationStageBudget::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	for (const TSharedRef<FNiagaraEmitterHandleViewModel>& EmitterHandleModel : Context.ViewModel->GetEmitterHandleViewModels())
	{
		// Skip disabled
		if ( EmitterHandleModel->GetIsEnabled() == false )
		{	
			continue;
		}

		// Simulation stages are GPU only currently
		FVersionedNiagaraEmitterData* EmitterData = EmitterHandleModel.Get().GetEmitterHandle()->GetEmitterData();
		if (EmitterData == nullptr)
		{
			continue;
		}

		if ( EmitterData->SimTarget != ENiagaraSimTarget::GPUComputeSim )
		{
			continue;
		}

		int32 TotalIterations = 0;
		int32 TotalEnabledStages = 0;
		for ( UNiagaraSimulationStageBase* SimStageBase : EmitterData->GetSimulationStages() )
		{
			UNiagaraSimulationStageGeneric* SimStage = Cast<UNiagaraSimulationStageGeneric>(SimStageBase);
			if ( SimStage == nullptr || SimStage->bEnabled == false )
			{
				continue;
			}

			const int32 StageNumIterations = SimStage->NumIterations.GetDefaultValue<int32>();
			++TotalEnabledStages;
			TotalIterations += StageNumIterations;
			if ( bMaxIterationsPerStageEnabled && StageNumIterations > MaxIterationsPerStage)
			{
				UNiagaraStackEmitterPropertiesItem* EmitterProperties = NiagaraValidation::GetStackEntry<UNiagaraStackEmitterPropertiesItem>(EmitterHandleModel.Get().GetEmitterStackViewModel());
				OutResults.Emplace(
					Severity,
					FText::Format(LOCTEXT("SimStageTooManyIterationsFormat", "Simulation Stage '{0}' has too many iterations"), FText::FromName(SimStage->SimulationStageName)),
					FText::Format(LOCTEXT("SimStageTooManyIterationsDetailedFormat", "Simulation Stage '{0}' has {1} iterations and we only allow {2}"), FText::FromName(SimStage->SimulationStageName), FText::AsNumber(StageNumIterations), FText::AsNumber(MaxIterationsPerStage)),
					EmitterProperties
				);
			}
		}

		if ( bMaxTotalIterationsEnabled && TotalIterations > MaxTotalIterations )
		{
			UNiagaraStackEmitterPropertiesItem* EmitterProperties = NiagaraValidation::GetStackEntry<UNiagaraStackEmitterPropertiesItem>(EmitterHandleModel.Get().GetEmitterStackViewModel());
			OutResults.Emplace(
				Severity,
				LOCTEXT("SimStageTooManyTotalIterationsFormat", "Emitter has too many total simulation stage iterations"),
				FText::Format(LOCTEXT("SimStageTooManyTotalIterationsDetailedFormat", "Emitter has {0} total simulation stage iterations and we only allow {1}"), FText::AsNumber(TotalIterations), FText::AsNumber(MaxTotalIterations)),
				EmitterProperties
			);
		}

		if ( bMaxSimulationStagesEnabled && TotalEnabledStages > MaxSimulationStages )
		{
			UNiagaraStackEmitterPropertiesItem* EmitterProperties = NiagaraValidation::GetStackEntry<UNiagaraStackEmitterPropertiesItem>(EmitterHandleModel.Get().GetEmitterStackViewModel());
			OutResults.Emplace(
				Severity,
				LOCTEXT("TooManySimStagesFormat", "Emitter has too many simulation stages"),
				FText::Format(LOCTEXT("TooManySimStagesDetailedFormat", "Emitter has {0} simulation stages active and we only allow {1}"), FText::AsNumber(TotalEnabledStages), FText::AsNumber(MaxSimulationStages)),
				EmitterProperties
			);
		}
	}
}

void UNiagaraValidationRule_TickDependencyCheck::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	if (!bCheckActorComponentInterface && !bCheckCameraDataInterface && !bCheckSkeletalMeshInterface)
	{
		return;
	}

	UNiagaraSystem* NiagaraSystem = &Context.ViewModel->GetSystem();
	if (!NiagaraSystem->bRequireCurrentFrameData)
	{
		return;
	}

	if (EffectTypesToExclude.Contains(TSoftObjectPtr<UNiagaraEffectType>(NiagaraSystem->GetEffectType())))
	{
		return;
	}

	TSet<UNiagaraDataInterface*> VisitedDIs;
	NiagaraSystem->ForEachScriptWithRuntimeData(
		[&](const UNiagaraScript* Script, const FNiagaraScriptRuntimeData* ScriptRuntimeData)
		{
			for ( const FNiagaraScriptResolvedDataInterfaceInfo& ResolvedDI : ScriptRuntimeData->GetResolvedDataInterfaces())
			{
				// Have we already encounted this DI?
				UNiagaraDataInterface* RuntimeDI = ResolvedDI.ResolvedDataInterface;
				if ( VisitedDIs.Contains(RuntimeDI) )
				{
					continue;
				}
				VisitedDIs.Add(RuntimeDI);

				// Should we generate issues for this DI?
				bool bWarnTickDependency = false;
				if (UNiagaraDataInterfaceCamera* CameraDataInterface = Cast<UNiagaraDataInterfaceCamera>(RuntimeDI))
				{
					bWarnTickDependency = bCheckCameraDataInterface && CameraDataInterface->bRequireCurrentFrameData;
				}
				else if (UNiagaraDataInterfaceSkeletalMesh* SkeletalMeshDataInterface = Cast<UNiagaraDataInterfaceSkeletalMesh>(RuntimeDI))
				{
					bWarnTickDependency = bCheckSkeletalMeshInterface && SkeletalMeshDataInterface->bRequireCurrentFrameData;
				}
				else if (UNiagaraDataInterfaceActorComponent* ActorComponentDataInterface = Cast<UNiagaraDataInterfaceActorComponent>(RuntimeDI))
				{
					bWarnTickDependency = bCheckActorComponentInterface && ActorComponentDataInterface->bRequireCurrentFrameData;
				}
				if (bWarnTickDependency == false)
				{
					continue;
				}

				// Generate issue
				UObject* StackObject = nullptr;
				if (ResolvedDI.ResolvedSourceEmitterName.Len() > 0)
				{
					for (const TSharedRef<FNiagaraEmitterHandleViewModel>& EmitterViewModel : Context.ViewModel->GetEmitterHandleViewModels())
					{
						if (EmitterViewModel->GetName() == FName(ResolvedDI.ResolvedSourceEmitterName))
						{
							StackObject = NiagaraValidation::GetStackEntry<UNiagaraStackEmitterPropertiesItem>(EmitterViewModel->GetEmitterStackViewModel());
							break;
						}
					}
				}
				else
				{
					StackObject = NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel());
				}

				if (StackObject == nullptr)
				{
					continue;
				}

				const FText DIClassText = FText::FromName(RuntimeDI->GetClass()->GetFName());
				const FText DIVariableText = FText::FromName(ResolvedDI.Name);
				FNiagaraValidationResult& ValiationResult = OutResults.Emplace_GetRef(
					Severity,
					LOCTEXT("TickDependencyCheckFormat", "Performance issue due to late ticking which may cause waits on the game thread."),
					FText::Format(LOCTEXT("TickDependencyCheckDetailedFormat", "'{0}' has a tick dependency that can removed by unchecking 'RequireCurrentFrameData' on the data interface.  This could introduce a frame of latency but will allow the system to execute immediatly in the frame.  Parameter Name '{1}'."), DIClassText, DIVariableText),
					StackObject
				);

				ValiationResult.Fixes.Emplace(
					FNiagaraValidationFix(
						LOCTEXT("TickDependencyCheckFix", "Disable RequireCurrentFrameData in System Properties"),
						FNiagaraValidationFixDelegate::CreateLambda(
							[WeakNiagaraSystem=MakeWeakObjectPtr(NiagaraSystem)]()
							{
								if (UNiagaraSystem* Sys = WeakNiagaraSystem.Get())
								{
									const FScopedTransaction Transaction(LOCTEXT("FixtSystemRequireCurrentFrameData", "System Require Current Frame Data Disabled"));
									Sys->Modify();
									Sys->bRequireCurrentFrameData = false;
								}
							}
						)
					)
				);
			}
		}
	);
}

void UNiagaraValidationRule_UserDataInterfaces::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	UNiagaraSystem* NiagaraSystem = &Context.ViewModel->GetSystem();
	const FNiagaraUserRedirectionParameterStore& ExposedParameters = NiagaraSystem->GetExposedParameters();
	if (ExposedParameters.GetDataInterfaces().Num() == 0)
	{
		return;
	}

	UObject* StackObject = NiagaraValidation::GetStackEntry<UNiagaraStackSystemPropertiesItem>(Context.ViewModel->GetSystemStackViewModel());
	for (const FNiagaraVariableWithOffset& Variable : ExposedParameters.ReadParameterVariables())
	{
		if (Variable.IsDataInterface() == false)
		{
			continue;
		}

		UClass* DIClass = Variable.GetType().GetClass();
		if (BannedDataInterfaces.Num() > 0 && !BannedDataInterfaces.Contains(DIClass))
		{
			continue;
		}


		if (AllowDataInterfaces.Num() > 0 && AllowDataInterfaces.Contains(DIClass))
		{
			continue;
		}

		if (bOnlyIncludeExposedUObjects && !NiagaraValidation::StructContainsUObjectProperty(DIClass))
		{
			continue;
		}

		const FText DIClassText = FText::FromName(DIClass->GetFName());
		const FText VariableText = FText::FromName(Variable.GetName());
		OutResults.Emplace(
			Severity,
			FText::Format(LOCTEXT("UserDataInterfaceFormat", "User DataInterface '{0}' should be removed."), VariableText),
			FText::Format(LOCTEXT("UserDataInterfaceDetailedFormat", "DataInterface '{0}' type '{1}' may cause issues when exposed to UEFN and reduce performance when creating an instance.  Consider moving to system level and use object parameter binding on the data interface instead."), VariableText, DIClassText),
			StackObject
		);
	}
}

void UNiagaraValidationRule_SingletonModule::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	// check to see if we're called from a module
	if (UNiagaraStackModuleItem* SourceModule = Cast<UNiagaraStackModuleItem>(Context.Source))
	{
		if (SourceModule->GetIsEnabled())
		{
			UNiagaraScript* ModuleScript = SourceModule->GetModuleNode().FunctionScript;
			TArray<UNiagaraStackModuleItem*> StackModuleItems =	NiagaraValidation::GetAllStackEntriesInSystem<UNiagaraStackModuleItem>(Context.ViewModel);
			for (UNiagaraStackModuleItem* Module : StackModuleItems)
			{
				// if another module in the same stack calls the same script, report it
				if (Module && Module != SourceModule && Module->GetIsEnabled() && Module->GetModuleNode().FunctionScript == ModuleScript && SourceModule->GetEmitterViewModel().Get() == Module->GetEmitterViewModel().Get())
				{
					if (bCheckDetailedUsageContext)
					{
						ENiagaraScriptUsage ModuleAUsage = FNiagaraStackGraphUtilities::GetOutputNodeUsage(SourceModule->GetModuleNode());
						ENiagaraScriptUsage ModuleBUsage = FNiagaraStackGraphUtilities::GetOutputNodeUsage(Module->GetModuleNode());
						if (ModuleAUsage != ModuleBUsage)
						{
							continue;
						}
					}
					OutResults.Emplace_GetRef(
						Severity,
						LOCTEXT("SingletonModuleError", "Module can only be used once per stack"),
						LOCTEXT("SingletonModuleErrorDetailed", "This module is intended to be used as a singleton, so only once per emitter or system stack.\nThis is usually the case when there is a data dependency between modules because they share written attributes."),
						SourceModule
					).Fixes.Emplace(
						FNiagaraValidationFix(
							LOCTEXT("SingletonModuleErrorFix", "Disable module"),
							FNiagaraValidationFixDelegate::CreateLambda(
								[WeakSourceModule=MakeWeakObjectPtr(SourceModule)]()
								{
									if (UNiagaraStackModuleItem* StackModule = WeakSourceModule.Get())
									{
										StackModule->SetEnabled(false);
									}
								}
							)
						)
					);
				}
			}
		}
	}
}

void UNiagaraValidationRule_NoMapForOnCpu::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	// gather all the modules in the system
	TArray<UNiagaraStackModuleItem*> AllModules;
	AllModules.Append(NiagaraValidation::GetStackEntries<UNiagaraStackModuleItem>(Context.ViewModel->GetSystemStackViewModel()));
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : EmitterHandleViewModels)
	{
		if (EmitterHandleModel->GetIsEnabled())
		{
			AllModules.Append(NiagaraValidation::GetStackEntries<UNiagaraStackModuleItem>(EmitterHandleModel.Get().GetEmitterStackViewModel()));
		}
	}

	for (UNiagaraStackModuleItem* Module : AllModules)
	{
		ENiagaraScriptUsage ScriptUsage = Module->GetOutputNode()->GetUsage();
		FNiagaraEmitterViewModel* EmitterViewModel = Module->GetEmitterViewModel().Get();
		FVersionedNiagaraEmitterData* EmitterData = EmitterViewModel ? EmitterViewModel->GetEmitter().GetEmitterData() : nullptr;
		if (!EmitterData)
		{
			continue;
		}

		if (EmitterData->SimTarget == ENiagaraSimTarget::GPUComputeSim && FNiagaraUtilities::ConvertScriptUsageToStaticSwitchContext(ScriptUsage) == ENiagaraScriptContextStaticSwitch::Particle)
		{
			// modules used in gpu scripts are ignored 
			continue;
		}

		if (UNiagaraGraph* Graph = Module->GetModuleNode().GetCalledGraph())
		{
			FObjectKey GraphKey(Graph);
			FGraphCheckResult& CheckResult = CachedResults.FindOrAdd(GraphKey);
			if (CheckResult.ChangeID != Graph->GetChangeID())
			{
				CheckResult.ChangeID = Graph->GetChangeID();
				CheckResult.bContainsMapForNode = false;
				
				TArray<UNiagaraNode*> TraversalNodes;
				Graph->BuildTraversal(TraversalNodes, ENiagaraScriptUsage::Module, FGuid());
				for (UNiagaraNode* TraversalNode : TraversalNodes)
				{
					if (TraversalNode->IsA<UNiagaraNodeParameterMapFor>() || TraversalNode->IsA<UNiagaraNodeParameterMapForWithContinue>())
					{
						CheckResult.bContainsMapForNode = true;
						break;
					}
				}
			}
			if (CheckResult.bContainsMapForNode)
			{
				OutResults.Emplace(
					Severity,
					LOCTEXT("NoMapForOnCpu", "Map for node doesn't work in cpu scripts"),
					LOCTEXT("NoMapForOnCpuDetailed", "This module contains a map for node, which does not work yet for cpu scripts.\nMap for nodes only work in particle gpu scripts. System and emitter scripts always run on the cpu."),
					Module
				);
			}
		}
	}
}

void UNiagaraValidationRule_ModuleSimTargetRestriction::CheckValidity(const FNiagaraValidationContext& Context,	TArray<FNiagaraValidationResult>& OutResults) const
{
	// check to see if we're called from a module
	UNiagaraStackModuleItem* SourceModule = Cast<UNiagaraStackModuleItem>(Context.Source);
	if ( SourceModule == nullptr || !SourceModule->GetIsEnabled())
	{
		return;
	}

	const ENiagaraScriptUsage ScriptUsage = SourceModule->GetOutputNode()->GetUsage();

	// system and emitter scripts are always cpu scripts
	if (FNiagaraUtilities::ConvertScriptUsageToStaticSwitchContext(ScriptUsage) != ENiagaraScriptContextStaticSwitch::Particle && SupportedSimTarget == ENiagaraSimTarget::GPUComputeSim)
	{
		OutResults.Emplace(
			Severity,
			LOCTEXT("SimTargetModuleCpuError", "This module only supports gpu sim targets"),
			LOCTEXT("SimTargetModuleCpuDetailedError", "This module is used in a system or emitter script (which are always executed on the cpu), but the module needs to run on the gpu. Place it in a particle script or simulation stage of a gpu emitter."),
			SourceModule
		);
		return;
	}
			
	TSharedPtr<FNiagaraEmitterViewModel> EmitterViewModel = SourceModule->GetEmitterViewModel();
	if (!EmitterViewModel.IsValid())
	{
		return;
	}

	FVersionedNiagaraEmitterData* EmitterData = EmitterViewModel->GetEmitter().GetEmitterData();
	if (!EmitterData)
	{
		return;
	}

	ENiagaraSimTarget SimTarget = EmitterViewModel->GetEmitter().GetEmitterData()->SimTarget;
	if (SimTarget != SupportedSimTarget)
	{
		FNiagaraValidationResult& Result = OutResults.Emplace_GetRef(
			Severity,
			LOCTEXT("SimTargetModuleError", "Module is not compatible with the current emitter sim target"),
			LOCTEXT("SimTargetModuleErrorDetailed", "This module has a restriction on the emitter sim target and can't run on both cpu/gpu emitters."),
			SourceModule
		);
		Result.Fixes.Emplace(
			FNiagaraValidationFix(
				FText::Format(LOCTEXT("SimTargetModuleErrorFix", "Change emitter sim target to {0}"), FText::FromString(SupportedSimTarget == ENiagaraSimTarget::CPUSim ? "CPUSim" : "GPUComputeSim")),
				FNiagaraValidationFixDelegate::CreateLambda(
					[WeakSourceModule=MakeWeakObjectPtr(SourceModule), NewSimTarget=SupportedSimTarget]()
					{
						if (UNiagaraStackModuleItem* StackModule = WeakSourceModule.Get())
						{
							TSharedPtr<FNiagaraEmitterViewModel> EmitterViewModel = StackModule->GetEmitterViewModel();
							if (EmitterViewModel.IsValid())
							{
								FVersionedNiagaraEmitter VersionedEmitter = EmitterViewModel->GetEmitter();
								if (FVersionedNiagaraEmitterData* VersionedEmitterData = VersionedEmitter.GetEmitterData())
								{
									const FScopedTransaction Transaction(LOCTEXT("ChangeSimTarget", "Change emitter sim target"));
									VersionedEmitter.Emitter->Modify();
									VersionedEmitterData->SimTarget = NewSimTarget;

									FProperty* SimTargetProperty = FindFProperty<FProperty>(FVersionedNiagaraEmitterData::StaticStruct(), GET_MEMBER_NAME_CHECKED(FVersionedNiagaraEmitterData, SimTarget));
									FPropertyChangedEvent PropertyChangedEvent(SimTargetProperty);
									VersionedEmitter.Emitter->PostEditChangeVersionedProperty(PropertyChangedEvent, VersionedEmitter.Version);

									UNiagaraSystem::RequestCompileForEmitter(VersionedEmitter);
								}
							}
						}
					}
				)
			)
		);
		Result.Fixes.Emplace(
			FNiagaraValidationFix(
				LOCTEXT("SimTargetModuleErrorFixDisable", "Disable module"),
				FNiagaraValidationFixDelegate::CreateLambda(
					[WeakSourceModule=MakeWeakObjectPtr(SourceModule)]()
					{
						if (UNiagaraStackModuleItem* StackModule = WeakSourceModule.Get())
						{
							StackModule->SetEnabled(false);
						}
					}
				)
			)
		);
	}
}

void UNiagaraValidationRule_MaterialUsage::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	TArray<TSharedRef<FNiagaraEmitterHandleViewModel>> EmitterHandleViewModels = Context.ViewModel->GetEmitterHandleViewModels();
	for (TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleModel : EmitterHandleViewModels)
	{
		if (EmitterHandleModel->GetIsEnabled() == false)
		{
			continue;
		}

		FVersionedNiagaraEmitterData* EmitterData = EmitterHandleModel.Get().GetEmitterHandle()->GetEmitterData();
		if (EmitterData == nullptr)
		{
			continue;
		}

		EmitterData->ForEachRenderer(
			[&OutResults, EmitterHandleModel, this](UNiagaraRendererProperties* RendererProperties)
			{
				TArray<FNiagaraRendererFeedback> Feedback;
				RendererProperties->GetRendererMaterialUsageFeedback(Feedback);
				if (Feedback.Num() == 0)
				{
					return;
				}

				OutResults.Emplace(
					FailedUsageSeverity,
					LOCTEXT("MissingMaterialUsage_Description", "Material usage flags are not set correctly."),
					FText::Format(LOCTEXT("MissingMaterialUsage", "Materials on renderer {0} are missing the usage flag required to render with."), FText::FromName(RendererProperties->GetFName())),
					NiagaraValidation::GetRendererStackItem(EmitterHandleModel.Get().GetEmitterStackViewModel(), RendererProperties)
				);
			}
		);
	}
}

void UNiagaraValidationRule_RequireLatestParentEmitterVersion::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	ForEachEmitterInContext(Context, [&, this](const FVersionedNiagaraEmitter& VersionedEmitter, UNiagaraStackEmitterPropertiesItem* EmitterProperties)
	{
		VersionedEmitter.Emitter->ForEachVersionData([&, this](const FVersionedNiagaraEmitterData& VersionedEmitterData)
		{
			const UNiagaraEmitter* ParentEmitter = VersionedEmitterData.VersionedParent.Emitter.Get();
			if (IsValid(ParentEmitter) == false)
			{
				return;
			}

			const FGuid UsedParentVersionGuid = VersionedEmitterData.VersionedParent.Version;
			const FVersionedNiagaraEmitterData* UsedParentVersionData = ParentEmitter->GetEmitterData(UsedParentVersionGuid);
			if (ensureMsgf(UsedParentVersionData != nullptr, TEXT("Using unknown or invalid parent emitter version")) == false)
			{
				return;
			}

			if (const FVersionedNiagaraEmitterData* LatestParentVersionData = VersionedEmitterData.VersionedParent.Emitter->GetLatestEmitterData())
			{
				if (LatestParentVersionData->Version <= UsedParentVersionData->Version)
				{
					return;
				}

				FNiagaraValidationResult& Result = OutResults.AddDefaulted_GetRef();
				Result.Severity = Severity;
				Result.SummaryText = FText::Format(LOCTEXT("NotLatestParentVersion_Title", "Not using latest version of parent emitter '{0}'"), FText::FromName(*GetPathNameSafe(ParentEmitter)));
				Result.Description = FText::Format(LOCTEXT("NotLatestParentVersion_Description", "Using version '{0}.{1}', but latest is '{2}.{3}'. Please consider updating to the latest version"),
					UsedParentVersionData->Version.MajorVersion, UsedParentVersionData->Version.MinorVersion,
					LatestParentVersionData->Version.MajorVersion, LatestParentVersionData->Version.MinorVersion);
				Result.SourceObject = TWeakObjectPtr { EmitterProperties };

				FNiagaraValidationFix& UpdateToLatestParentFix = Result.Fixes.AddDefaulted_GetRef();
				UpdateToLatestParentFix.Description = LOCTEXT("UpgradeToLatestParentVersion", "Upgrade to latest parent version.");
				UpdateToLatestParentFix.FixDelegate = FNiagaraValidationFixDelegate::CreateWeakLambda(EmitterProperties, [EmitterProperties, LatestParentVersionGuid = LatestParentVersionData->Version.VersionGuid]()
				{
					TSharedRef<FNiagaraEmitterViewModel> EmitterViewModel = EmitterProperties->GetEmitterViewModel().ToSharedRef();
					TSharedRef<FNiagaraSystemViewModel> SystemViewModel = EmitterProperties->GetSystemViewModel();
					FNiagaraEditorUtilities::SwitchParentEmitterVersion(EmitterViewModel, SystemViewModel, LatestParentVersionGuid);
				});
			}
		});
	});
}

template<class ObjectType>
static bool ObjectIsInSoftObjectArray(const TArray<TSoftObjectPtr<ObjectType>>& ObjectArray, const ObjectType* ObjectToFind)
{
	const TSoftObjectPtr<const ObjectType> SoftObjectToFindPtr { ObjectToFind };
	return ObjectArray.Contains(SoftObjectToFindPtr);
}

template<class T>
static FString JoinSoftObjectArrayAsString(const TArray<TSoftObjectPtr<T>>& ObjectArray, const TCHAR* Separator)
{
	FString Result;
	if (ObjectArray.IsEmpty())
	{
		return Result;
	}

	Result = ObjectArray[0].ToString();
	for (int32 Idx = 1; Idx < ObjectArray.Num(); ++Idx)
	{
		Result += Separator + ObjectArray[Idx].ToString();
	}

	return Result;
}

void UNiagaraValidationRule_RequireParentEmitter::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	if (AllowedParentEmitters.IsEmpty())
	{
		return;
	}

	const FString AllowedParentEmitterString = JoinSoftObjectArrayAsString(AllowedParentEmitters, TEXT(", "));
	const FText AllowedParentEmittersText = FText::FromString(AllowedParentEmitterString);

	ForEachEmitterInContext(Context, [&, this](const FVersionedNiagaraEmitter& VersionedEmitter, UNiagaraStackEmitterPropertiesItem* EmitterProperties)
	{
		VersionedEmitter.Emitter->ForEachVersionData([&, this](const FVersionedNiagaraEmitterData& VersionedEmitterData)
		{
			// Ignore lightweight (stateless) emitters
			TSharedPtr<FNiagaraEmitterHandleViewModel> EmitterHandleViewModel = Context.ViewModel->GetEmitterHandleViewModelForEmitter(VersionedEmitter);
			if (EmitterHandleViewModel.IsValid() &&
			    EmitterHandleViewModel->GetEmitterHandle() != nullptr &&
			    EmitterHandleViewModel->GetEmitterHandle()->GetEmitterMode() == ENiagaraEmitterMode::Stateless)
			{
				return;
			}

			const UNiagaraEmitter* ParentEmitter = VersionedEmitterData.VersionedParent.Emitter.Get();
			if (IsValid(ParentEmitter) == false)
			{
				if (bMustHaveParentEmitter)
				{
					FNiagaraValidationResult& Result = OutResults.AddDefaulted_GetRef();
					Result.Severity = Severity;
					Result.SummaryText = LOCTEXT("NoParentEmitter_Title", "No parent emitter set");
					Result.Description = LOCTEXT("NoParentEmitter_Description", "The emitter does not have a parent emitter. Please set one");
					Result.SourceObject = TWeakObjectPtr { EmitterProperties };
				}
				return;
			}

			if (ObjectIsInSoftObjectArray(AllowedParentEmitters, ParentEmitter))
			{
				return;
			}

			FNiagaraValidationResult& Result = OutResults.AddDefaulted_GetRef();
			Result.Severity = Severity;
			Result.SummaryText = FText::Format(LOCTEXT("InvalidParentEmitter_Title", "Parent emitter '{0}' is not allowed"), FText::FromName(*GetPathNameSafe(ParentEmitter)));
			Result.Description = FText::Format(LOCTEXT("InvalidParentEmitter_Description", "Please recreate the emitter using one of the following as the parent: {0}"), AllowedParentEmittersText);
			Result.SourceObject = TWeakObjectPtr { EmitterProperties };
		});
	});
}

bool UNiagaraValidationRule_FXMeshProperties::HasBodySetupCollision(const TNotNull<UStaticMesh*> InMesh) const
{	
	const UBodySetup* BodySetup = InMesh->GetBodySetup();
	if (BodySetup == nullptr)
	{
		return false;
	}

	if (BodySetup->AggGeom.GetElementCount() > 0)
	{
		return true;
	}

	if (BodySetup->GetCollisionTraceFlag() == CTF_UseComplexAsSimple)
	{
		return true;
	}

	return false;
}

void UNiagaraValidationRule_FXMeshProperties::AddDisableNaniteFix(FNiagaraValidationResult& InOutResult, TNotNull<UStaticMesh*> InMesh) const
{
	FNiagaraValidationFix& Fix = InOutResult.Fixes.AddDefaulted_GetRef();
	Fix.Description = FText::Format(LOCTEXT("FXMesh_DisableNaniteFix", "Disable Nanite on '{0}'"),
		FText::FromString(InMesh->GetName()));

	const TWeakObjectPtr<const UNiagaraValidationRule_FXMeshProperties> WeakRule = this;
	const TWeakObjectPtr<UStaticMesh> WeakMesh = InMesh;
	Fix.FixDelegate = FNiagaraValidationFixDelegate::CreateLambda([WeakRule, WeakMesh]()
		{
			const UNiagaraValidationRule_FXMeshProperties* Rule = WeakRule.Get();
			UStaticMesh* Mesh = WeakMesh.Get();
			if (Rule == nullptr || !IsValid(Mesh))
			{
				return;
			}

			{
				FScopedTransaction Transaction(LOCTEXT("FXMesh_DisableNaniteTransaction", "Disable Nanite on FX Mesh"));
				Mesh->Modify();
				Mesh->GetNaniteSettings().bEnabled = 0;
				Mesh->PostEditChange();
			}

			UEditorLoadingAndSavingUtils::SavePackagesWithDialog({ Mesh->GetOutermost() }, false);
		});
}

void UNiagaraValidationRule_FXMeshProperties::AddRemoveCollisionFix(FNiagaraValidationResult& InOutResult, TNotNull<UStaticMesh*> InMesh) const
{
	FNiagaraValidationFix& Fix = InOutResult.Fixes.AddDefaulted_GetRef();
	Fix.Description = FText::Format(LOCTEXT("FXMesh_RemoveCollisionFix", "Remove collision from '{0}'"),
		FText::FromString(InMesh->GetName()));

	const TWeakObjectPtr<const UNiagaraValidationRule_FXMeshProperties> WeakRule = this;
	const TWeakObjectPtr<UStaticMesh> WeakMesh = InMesh;
	Fix.FixDelegate = FNiagaraValidationFixDelegate::CreateLambda([WeakRule, WeakMesh]()
		{
			const UNiagaraValidationRule_FXMeshProperties* Rule = WeakRule.Get();
			UStaticMesh* Mesh = WeakMesh.Get();
			if (Rule == nullptr || !IsValid(Mesh))
			{
				return;
			}

			{
				FScopedTransaction Transaction(LOCTEXT("FXMesh_RemoveCollisionTransaction", "Remove Collision from FX Mesh"));
				Mesh->Modify();

				if (UBodySetup* BodySetup = Mesh->GetBodySetup())
				{
					BodySetup->Modify();
					BodySetup->RemoveSimpleCollision();
					BodySetup->CollisionTraceFlag = CTF_UseDefault;
					BodySetup->InvalidatePhysicsData();
				}

				FMeshSectionInfoMap& SectionInfoMap = Mesh->GetSectionInfoMap();
				const int32 NumLODs = Mesh->GetNumSourceModels();
				for (int32 LODIndex = 0; LODIndex < NumLODs; ++LODIndex)
				{
					const int32 NumSections = SectionInfoMap.GetSectionNumber(LODIndex);
					for (int32 SectionIndex = 0; SectionIndex < NumSections; ++SectionIndex)
					{
						FMeshSectionInfo SectionInfo = SectionInfoMap.Get(LODIndex, SectionIndex);
						if (SectionInfo.bEnableCollision)
						{
							SectionInfo.bEnableCollision = false;
							SectionInfoMap.Set(LODIndex, SectionIndex, SectionInfo);
						}
					}
				}

				Mesh->PostEditChange();
			}

			UEditorLoadingAndSavingUtils::SavePackagesWithDialog({ Mesh->GetOutermost() }, false);
		});
}

void UNiagaraValidationRule_FXMeshProperties::AddDisableShadowsFix(FNiagaraValidationResult& InOutResult, TNotNull<UStaticMesh*> InMesh) const
{	

	FNiagaraValidationFix& Fix = InOutResult.Fixes.AddDefaulted_GetRef();
	Fix.Description = FText::Format(LOCTEXT("FXMesh_DisableShadowsFix", "Disable shadows on all sections of '{0}'"),
		FText::FromString(InMesh->GetName()));

	const TWeakObjectPtr<const UNiagaraValidationRule_FXMeshProperties> WeakRule = this;
	const TWeakObjectPtr<UStaticMesh> WeakMesh = InMesh;
	Fix.FixDelegate = FNiagaraValidationFixDelegate::CreateLambda([WeakRule, WeakMesh]()
		{
			const UNiagaraValidationRule_FXMeshProperties* Rule = WeakRule.Get();
			UStaticMesh* Mesh = WeakMesh.Get();
			if (Rule == nullptr || !IsValid(Mesh))
			{
				return;
			}

			{
				FScopedTransaction Transaction(LOCTEXT("FXMesh_DisableShadowsTransaction", "Disable Shadows on FX Mesh"));
				Mesh->Modify();

				FMeshSectionInfoMap& SectionInfoMap = Mesh->GetSectionInfoMap();
				const int32 NumLODs = Mesh->GetNumSourceModels();
				for (int32 LODIndex = 0; LODIndex < NumLODs; ++LODIndex)
				{
					const int32 NumSections = SectionInfoMap.GetSectionNumber(LODIndex);
					for (int32 SectionIndex = 0; SectionIndex < NumSections; ++SectionIndex)
					{
						FMeshSectionInfo SectionInfo = SectionInfoMap.Get(LODIndex, SectionIndex);
						if (SectionInfo.bCastShadow)
						{
							SectionInfo.bCastShadow = false;
							SectionInfoMap.Set(LODIndex, SectionIndex, SectionInfo);
						}
					}
				}

				Mesh->PostEditChange();
			}

			UEditorLoadingAndSavingUtils::SavePackagesWithDialog({ Mesh->GetOutermost() }, false);
		});
}

void UNiagaraValidationRule_FXMeshProperties::CheckValidity(const FNiagaraValidationContext& Context, TArray<FNiagaraValidationResult>& OutResults) const
{
	for (const TSharedRef<FNiagaraEmitterHandleViewModel>& EmitterHandleModel : Context.ViewModel->GetEmitterHandleViewModels())
	{
		if (!EmitterHandleModel->GetIsEnabled())
		{
			continue;
		}

		FNiagaraEmitterHandle* EmitterHandle = EmitterHandleModel.Get().GetEmitterHandle();
		if (EmitterHandle == nullptr)
		{
			continue;
		}

		const FVersionedNiagaraEmitterData* EmitterData = EmitterHandle->GetEmitterData();
		if (EmitterData == nullptr)
		{
			continue;
		}

		UNiagaraStackViewModel* EmitterStackViewModel = EmitterHandleModel.Get().GetEmitterStackViewModel();

		for (UNiagaraRendererProperties* RendererProperties : EmitterData->GetRenderers())
		{
			UNiagaraMeshRendererProperties* MeshRenderer = Cast<UNiagaraMeshRendererProperties>(RendererProperties);
			if (MeshRenderer == nullptr)
			{
				continue;
			}

			UNiagaraStackRendererItem* RendererStackItem = NiagaraValidation::GetRendererStackItem(EmitterStackViewModel, MeshRenderer);

			for (int32 MeshSlotIndex = 0; MeshSlotIndex < MeshRenderer->Meshes.Num(); ++MeshSlotIndex)
			{
				UStaticMesh* StaticMesh = MeshRenderer->Meshes[MeshSlotIndex].Mesh;
				if (StaticMesh == nullptr)
				{
					continue;
				}

				const FText MeshNameText = FText::FromString(StaticMesh->GetName());

				FFormatNamedArguments BaseArgs;
				BaseArgs.Add(TEXT("MeshName"), MeshNameText);
				BaseArgs.Add(TEXT("MeshSlot"), FText::AsNumber(MeshSlotIndex));

				// Nanite must be disabled.
				if (NaniteSeverity.IsSet() && StaticMesh->GetNaniteSettings().bEnabled != 0)
				{
					FNiagaraValidationResult Result(NaniteSeverity.GetValue(),
						LOCTEXT("FXMesh_NaniteEnabledSummary", "FX mesh has Nanite enabled"),
						FText::Format(
							LOCTEXT("FXMesh_NaniteEnabledDesc", "Slot {MeshSlot}: Static Mesh '{MeshName}' has Nanite enabled. Open the mesh and uncheck 'Enable Nanite Support' in its Nanite Settings."),
							BaseArgs),
						RendererStackItem);
					AddDisableNaniteFix(Result, StaticMesh);
					OutResults.Add(Result);
				}

				// No body-setup collision.
				if (CollisionSeverity.IsSet() && HasBodySetupCollision(StaticMesh))
				{
					FNiagaraValidationResult Result(CollisionSeverity.GetValue(),
						LOCTEXT("FXMesh_HasCollisionSummary", "FX mesh has collision"),
						FText::Format(
							LOCTEXT("FXMesh_HasCollisionDesc", "Slot {MeshSlot}: Static Mesh '{MeshName}' has collision. Open the mesh, remove its collision primitives, and set Collision Complexity to 'No Collision'."),
							BaseArgs),
						RendererStackItem);
					AddRemoveCollisionFix(Result, StaticMesh);
					OutResults.Add(Result);
				}				

				// No LOD section may cast shadows.
				if (ShadowsSeverity.IsSet())
				{
					const FMeshSectionInfoMap& SectionInfoMap = StaticMesh->GetSectionInfoMap();
					const int32 NumLODs = StaticMesh->GetNumSourceModels();

					TArray<FText> ShadowCastingSections;
					for (int32 LODIndex = 0; LODIndex < NumLODs; ++LODIndex)
					{
						const int32 NumSections = SectionInfoMap.GetSectionNumber(LODIndex);
						for (int32 SectionIndex = 0; SectionIndex < NumSections; ++SectionIndex)
						{
							const FMeshSectionInfo SectionInfo = SectionInfoMap.Get(LODIndex, SectionIndex);
							if (SectionInfo.bCastShadow)
							{
								ShadowCastingSections.Emplace(FText::FromString(FString::Printf(TEXT("LOD%d:Section%d"), LODIndex, SectionIndex)));
							}
						}
					}

					if (!ShadowCastingSections.IsEmpty())
					{
						FFormatNamedArguments ShadowArgs = BaseArgs;
						ShadowArgs.Add(TEXT("Sections"), FText::Join(LOCTEXT("FXMesh_SectionSeparator", ", "), ShadowCastingSections));

						FNiagaraValidationResult Result(ShadowsSeverity.GetValue(),
							LOCTEXT("FXMesh_SectionsCastShadowsSummary", "FX mesh casts shadows"),
							FText::Format(
								LOCTEXT("FXMesh_SectionsCastShadowsDesc", "Slot {MeshSlot}: Static Mesh '{MeshName}' has one or more sections that cast shadows: {Sections}. Open the mesh, expand each LOD, and uncheck 'Cast Shadow' on every section."),
								ShadowArgs),
							RendererStackItem);
						AddDisableShadowsFix(Result, StaticMesh);
						OutResults.Add(Result);
					}
				}
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
