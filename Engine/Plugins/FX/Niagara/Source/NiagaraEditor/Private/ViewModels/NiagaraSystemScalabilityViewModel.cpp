// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewModels/NiagaraSystemScalabilityViewModel.h"

#include "NiagaraTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include "ViewModels/NiagaraSystemViewModel.h"
#include "NiagaraSystem.h"
#include "NiagaraPlatformSet.h"
#include "ISequencerModule.h"
#include "Toolkits/NiagaraSystemToolkit.h"
#include "DeviceProfiles/DeviceProfile.h"
#include "DeviceProfiles/DeviceProfileManager.h"
#include "Modules/ModuleManager.h"
#include "Toolkits/SystemToolkitModes/NiagaraSystemToolkitModeBase.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraSystemScalabilityViewModel)

#define LOCTEXT_NAMESPACE "NiagaraSystemScalabilityViewModel"

UNiagaraSystemScalabilityViewModel::UNiagaraSystemScalabilityViewModel()
	: SystemViewModel(nullptr)
{
}

void UNiagaraSystemScalabilityViewModel::Initialize(TSharedRef<FNiagaraSystemViewModel> InSystemViewModel)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(UNiagaraSystemScalabilityViewModel::Initialize, NiagaraChannel);

	SystemViewModel = InSystemViewModel;

	PreviewPlatforms = MakeShared<FNiagaraPlatformSet>(FNiagaraPlatformSet::CreateQualityLevelMask(3));
}

bool UNiagaraSystemScalabilityViewModel::IsValid() const
{
	return SystemViewModel != nullptr;
}

bool UNiagaraSystemScalabilityViewModel::IsActive() const
{
	return GetSystemViewModel().Pin()->GetWorkflowMode() == FNiagaraSystemToolkitModeBase::ScalabilityModeName;
}

ITargetPlatform* UNiagaraSystemScalabilityViewModel::ResolvePreviewTargetPlatform() const
{
	if (!PreviewDeviceProfile.IsSet() || !PreviewDeviceProfile.GetValue())
	{
		return nullptr;
	}
	const FString& DeviceType = PreviewDeviceProfile.GetValue()->DeviceType;
	if (DeviceType.IsEmpty())
	{
		return nullptr;
	}
	ITargetPlatform* Platform = GetTargetPlatformManager()->FindTargetPlatform(DeviceType);
	if (!Platform)
	{
		UE_LOG(LogNiagaraEditor, Warning, TEXT("NiagaraScalability: could not resolve ITargetPlatform for DeviceType '%s' — cook-pruning preview will be skipped"), *DeviceType);
	}
	return Platform;
}

void UNiagaraSystemScalabilityViewModel::RequestCookPruningCompile(UNiagaraSystem& System, const ITargetPlatform* TargetPlatform)
{
	if (TargetPlatform && FNiagaraPlatformSet::ShouldPruneEmittersOnCook(TargetPlatform->IniPlatformName()))
	{
		System.RequestCompile(true, nullptr, TargetPlatform);
	}
	else
	{
		System.RequestCompile(true);
	}
}

void UNiagaraSystemScalabilityViewModel::UpdatePreviewDeviceProfile(UDeviceProfile* DeviceProfile)
{
	if(DeviceProfile)
	{
		PreviewDeviceProfile = DeviceProfile;
	}
	else
	{
		PreviewDeviceProfile.Reset();
	}

	FNiagaraPlatformSet::InvalidateCachedData();
	UNiagaraSystem& System = GetSystemViewModel().Pin()->GetSystem();
	System.UpdateScalability();

	if (bPreviewCookPruning)
	{
		RequestCookPruningCompile(System, ResolvePreviewTargetPlatform());
	}

	//Ensure we properly reset the preview system.
	GetSystemViewModel().Pin()->ResetSystem(FNiagaraSystemViewModel::ETimeResetMode::AllowResetTime, FNiagaraSystemViewModel::EMultiResetMode::ResetThisInstance, FNiagaraSystemViewModel::EReinitMode::ReinitializeSystem);
}

void UNiagaraSystemScalabilityViewModel::SetPreviewCookPruning(bool bEnabled)
{
	bPreviewCookPruning = bEnabled;
	UNiagaraSystem& System = GetSystemViewModel().Pin()->GetSystem();
	if (bEnabled)
	{
		ITargetPlatform* TargetPlatform = ResolvePreviewTargetPlatform();
		if (TargetPlatform && FNiagaraPlatformSet::ShouldPruneEmittersOnCook(TargetPlatform->IniPlatformName()))
		{
			System.RequestCompile(true, nullptr, TargetPlatform);
		}
	}
	else
	{
		System.RequestCompile(true);
	}
}

void UNiagaraSystemScalabilityViewModel::OnGlobalPreviewPlatformChanged(const ITargetPlatform* TargetPlatform)
{
	if (!bPreviewCookPruning)
	{
		return;
	}
	UNiagaraSystem& System = GetSystemViewModel().Pin()->GetSystem();
	RequestCookPruningCompile(System, TargetPlatform);
}

void UNiagaraSystemScalabilityViewModel::UpdatePreviewQualityLevel(int32 QualityLevel)
{
	PreviewPlatforms->QualityLevelMask = 0;
	PreviewPlatforms->SetEnabledForEffectQuality(QualityLevel, true);

	FNiagaraPlatformSet::InvalidateCachedData();
	GetSystemViewModel().Pin()->GetSystem().UpdateScalability();

	//Ensure we properly reset the preview system.
	GetSystemViewModel().Pin()->ResetSystem(FNiagaraSystemViewModel::ETimeResetMode::AllowResetTime, FNiagaraSystemViewModel::EMultiResetMode::ResetThisInstance, FNiagaraSystemViewModel::EReinitMode::ReinitializeSystem);
}

bool UNiagaraSystemScalabilityViewModel::IsPlatformActive(const FNiagaraPlatformSet& PlatformSet)
{
	TOptional<TObjectPtr<UDeviceProfile>> DeviceProfile = GetPreviewDeviceProfile();
	UDeviceProfileManager& DeviceProfileManager = UDeviceProfileManager::Get();
	int32 PreviewQualityLevel = FNiagaraPlatformSet::QualityLevelFromMask(PreviewPlatforms->QualityLevelMask);
	return PlatformSet.IsEnabled(DeviceProfile.Get(DeviceProfileManager.GetActiveProfile()), PreviewQualityLevel, true).bIsActive;
}

// void UNiagaraSystemScalabilityViewModel::NavigateToScalabilityProperty(UObject* Object, FName PropertyName)
// {
// 	TArray<UNiagaraOverviewNode*> OverviewNodes;
// 	GetSystemViewModel().Pin()->GetOverviewGraphViewModel()->GetGraph()->GetNodesOfClass<UNiagaraOverviewNode>(OverviewNodes);
// 	
// 	for(UNiagaraOverviewNode* Node : OverviewNodes)
// 	{
// 		if(FNiagaraEmitterHandle* EmitterHandle = Node->TryGetEmitterHandle())
// 		{
// 			if(Object == EmitterHandle->GetInstance())
// 			{
// 				GetSystemViewModel().Pin()->GetOverviewGraphViewModel()->GetNodeSelection()->SetSelectedObject(Node);
// 				break;
// 			}
// 		}
// 		else if(Object == Node->GetOwningSystem())
// 		{
// 			GetSystemViewModel().Pin()->GetOverviewGraphViewModel()->GetNodeSelection()->SetSelectedObject(Node);
// 			break;
// 		}
// 	}
//
// 	ScalabilityPropertySelectedDelegate.Broadcast(PropertyName);
// }

#undef LOCTEXT_NAMESPACE // NiagaraSystemScalabilityViewModel

