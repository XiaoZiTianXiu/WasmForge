// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewModels/Stack/NiagaraStackRenderersOwner.h"

#include "AssetOperations/NiagaraRendererAssetOperations.h"

#include "NiagaraTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include "Framework/Notifications/NotificationManager.h"
#include "NiagaraEditorModule.h"
#include "NiagaraEditorStyle.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraScriptMergeManager.h"
#include "Stateless/NiagaraStatelessEmitter.h"
#include "Styling/CoreStyle.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/NiagaraEmitterViewModel.h"
#include "ViewModels/Stack/NiagaraStackRendererItem.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "NiagaraRenderersOwner"

TSharedRef<INiagaraStackRenderersOwner> FNiagaraStackRenderersOwnerStandard::CreateShared(TSharedRef<FNiagaraEmitterViewModel> EmitterViewModel)
{
	TSharedRef<FNiagaraStackRenderersOwnerStandard> SharedInstance = MakeShared<FNiagaraStackRenderersOwnerStandard>();
	SharedInstance->Initialize(EmitterViewModel);
	return SharedInstance;
}

void FNiagaraStackRenderersOwnerStandard::Initialize(TSharedRef<FNiagaraEmitterViewModel> EmitterViewModel)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(FNiagaraStackRenderersOwnerStandard::Initialize, NiagaraChannel);

	EmitterWeak = EmitterViewModel->GetEmitter().ToWeakPtr();
	if (UNiagaraEmitter* Emitter = EmitterWeak.Emitter.Get())
	{
		Emitter->OnRenderersChanged().AddSP(this->AsShared(), &FNiagaraStackRenderersOwnerStandard::EmitterRenderersChanged);
	}
}

FNiagaraStackRenderersOwnerStandard::~FNiagaraStackRenderersOwnerStandard()
{
	TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(FNiagaraStackRenderersOwnerStandard::~FNiagaraStackRenderersOwnerStandard, NiagaraChannel);

	if (EmitterWeak.IsValid())
	{
		EmitterWeak.Emitter->OnRenderersChanged().RemoveAll(this);
	}
}

bool FNiagaraStackRenderersOwnerStandard::IsValid() const
{
	return EmitterWeak.IsValid();
}

UObject* FNiagaraStackRenderersOwnerStandard::GetOwnerObject() const
{
	return EmitterWeak.IsValid() ? EmitterWeak.Emitter.Get() : nullptr;
}

void FNiagaraStackRenderersOwnerStandard::GetRenderers(TArray<UNiagaraRendererProperties*>& OutRenderers) const
{
	if (EmitterWeak.IsValid())
	{
		OutRenderers.Append(EmitterWeak.GetEmitterData()->GetRenderers());
	}
}

void FNiagaraStackRenderersOwnerStandard::AddRenderer(UNiagaraRendererProperties* RendererToAdd)
{
	if (EmitterWeak.IsValid())
	{
		EmitterWeak.Emitter->AddRenderer(RendererToAdd, EmitterWeak.Version);

		FVersionedNiagaraEmitterData* EmitterData = EmitterWeak.GetEmitterData();
		bool bVarsAdded = false;
		TArray<FNiagaraVariable> MissingAttributes = UNiagaraStackRendererItem::GetMissingVariables(RendererToAdd, EmitterData);
		for (int32 i = 0; i < MissingAttributes.Num(); i++)
		{
			if (UNiagaraStackRendererItem::AddMissingVariable(EmitterData, MissingAttributes[i]))
			{
				bVarsAdded = true;
			}
		}

		FNiagaraSystemUpdateContext SystemUpdate(EmitterWeak.ResolveWeakPtr(), true);

		if (bVarsAdded)
		{
			FNotificationInfo Info(LOCTEXT("AddedVariables", "One or more variables have been added to the Spawn script to support the added renderer."));
			Info.ExpireDuration = 5.0f;
			Info.bFireAndForget = true;
			Info.Image = FCoreStyle::Get().GetBrush(TEXT("MessageLog.Info"));
			FSlateNotificationManager::Get().AddNotification(Info);
		}
	}
}

void FNiagaraStackRenderersOwnerStandard::RemoveRenderer(UNiagaraRendererProperties* Renderer)
{
	if (EmitterWeak.IsValid())
	{
		EmitterWeak.Emitter->RemoveRenderer(Renderer, EmitterWeak.Version);
	}
}

bool FNiagaraStackRenderersOwnerStandard::CanMoveRenderer(const UNiagaraRendererProperties* Renderer, int32 NewIndex, bool bIsForDataProcessingOnly) const
{
	const FVersionedNiagaraEmitter Emitter = EmitterWeak.ResolveWeakPtr();
	// HasBaseEmitter treats processing-only stacks as non-inherited to avoid merge processing, even when the asset has a parent.
	return UE::Niagara::AssetOperations::CanMoveRenderer(Emitter, Renderer, NewIndex)
		&& (bIsForDataProcessingOnly || !UE::Niagara::AssetOperations::HasBaseRenderer(Emitter, Renderer));
}

void FNiagaraStackRenderersOwnerStandard::MoveRenderer(UNiagaraRendererProperties* Renderer, int32 NewIndex, bool bIsForDataProcessingOnly)
{
	if (CanMoveRenderer(Renderer, NewIndex, bIsForDataProcessingOnly))
	{
		// Stack commands own the transaction, including drag-copy's add and positioning steps.
		UE::Niagara::AssetOperations::MoveRenderer(EmitterWeak.ResolveWeakPtr(), Renderer, NewIndex, false);
	}
}

bool FNiagaraStackRenderersOwnerStandard::HasBaseRenderer(UNiagaraRendererProperties* Renderer) const
{
	return UE::Niagara::AssetOperations::HasBaseRenderer(EmitterWeak.ResolveWeakPtr(), Renderer);
}

bool FNiagaraStackRenderersOwnerStandard::IsRendererDifferentFromBase(UNiagaraRendererProperties* Renderer) const
{
	bool bRendererIsDifferentFromBase = false;
	if (EmitterWeak.IsValid() && Renderer != nullptr)
	{
		TSharedRef<FNiagaraScriptMergeManager> MergeManager = FNiagaraScriptMergeManager::Get();
		FVersionedNiagaraEmitter BaseEmitter = EmitterWeak.GetEmitterData()->GetParent();
		bRendererIsDifferentFromBase = BaseEmitter.Emitter != nullptr && MergeManager->IsRendererDifferentFromBase(EmitterWeak.ResolveWeakPtr(), BaseEmitter, Renderer->GetMergeId());
	}
	return bRendererIsDifferentFromBase;
}

void FNiagaraStackRenderersOwnerStandard::ResetRendererToBase(UNiagaraRendererProperties* Renderer) const
{
	if (EmitterWeak.IsValid() && Renderer != nullptr)
	{
		TSharedRef<FNiagaraScriptMergeManager> MergeManager = FNiagaraScriptMergeManager::Get();
		FVersionedNiagaraEmitter BaseEmitter = EmitterWeak.GetEmitterData()->GetParent();
		MergeManager->ResetRendererToBase(EmitterWeak.ResolveWeakPtr(), BaseEmitter, Renderer->GetMergeId());
	}
}

TSharedRef<INiagaraStackRenderersOwner> FNiagaraStackRenderersOwnerStateless::CreateShared(TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleViewModel)
{
	TSharedRef<FNiagaraStackRenderersOwnerStateless> SharedInstance = MakeShared<FNiagaraStackRenderersOwnerStateless>();
	SharedInstance->Initialize(EmitterHandleViewModel);
	return SharedInstance;
}

void FNiagaraStackRenderersOwnerStateless::Initialize(TSharedRef<FNiagaraEmitterHandleViewModel> EmitterHandleViewModel)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(FNiagaraStackRenderersOwnerStateless::Initialize, NiagaraChannel);

	StatelessEmitterWeak = EmitterHandleViewModel->GetEmitterHandle()->GetStatelessEmitter();
	if (StatelessEmitterWeak.IsValid())
	{
		StatelessEmitterWeak->OnRenderersChanged().AddSP(this->AsShared(), &FNiagaraStackRenderersOwnerStateless::EmitterRenderersChanged);
	}
}

FNiagaraStackRenderersOwnerStateless::~FNiagaraStackRenderersOwnerStateless()
{
	TRACE_CPUPROFILER_EVENT_SCOPE_ON_CHANNEL(FNiagaraStackRenderersOwnerStateless::~FNiagaraStackRenderersOwnerStateless, NiagaraChannel);

	if (StatelessEmitterWeak.IsValid())
	{
		StatelessEmitterWeak->OnRenderersChanged().RemoveAll(this);
	}
}

bool FNiagaraStackRenderersOwnerStateless::IsValid() const
{
	return StatelessEmitterWeak.IsValid();
}

UObject* FNiagaraStackRenderersOwnerStateless::GetOwnerObject() const
{
	return StatelessEmitterWeak.Get();
}

void FNiagaraStackRenderersOwnerStateless::GetRenderers(TArray<UNiagaraRendererProperties*>& OutRenderers) const
{
	if (StatelessEmitterWeak.IsValid())
	{
		OutRenderers.Append(StatelessEmitterWeak->GetRenderers());
	}
}

bool FNiagaraStackRenderersOwnerStateless::SupportsRendererClass(const UClass* RendererClass) const
{
	static const FName NAME_SupportsStateless("SupportsStateless");
	return RendererClass->HasMetaData(NAME_SupportsStateless);
}

void FNiagaraStackRenderersOwnerStateless::AddRenderer(UNiagaraRendererProperties* RendererToAdd)
{
	if (StatelessEmitterWeak.IsValid())
	{
		StatelessEmitterWeak->AddRenderer(RendererToAdd, FGuid());
	}
}

void FNiagaraStackRenderersOwnerStateless::RemoveRenderer(UNiagaraRendererProperties* Renderer)
{
	if (StatelessEmitterWeak.IsValid())
	{
		StatelessEmitterWeak->RemoveRenderer(Renderer, FGuid());
	}
}

bool FNiagaraStackRenderersOwnerStateless::CanMoveRenderer(const UNiagaraRendererProperties* Renderer, int32 NewIndex, bool bIsForDataProcessingOnly) const
{
	return UE::Niagara::AssetOperations::CanMoveRenderer(StatelessEmitterWeak.Get(), Renderer, NewIndex);
}

void FNiagaraStackRenderersOwnerStateless::MoveRenderer(UNiagaraRendererProperties* Renderer, int32 NewIndex, bool bIsForDataProcessingOnly)
{
	UE::Niagara::AssetOperations::MoveRenderer(StatelessEmitterWeak.Get(), Renderer, NewIndex, false);
}

const FSlateBrush* FNiagaraStackRenderersOwnerStateless::GetIconBrush() const
{
	return FNiagaraEditorStyle::Get().GetBrush("NiagaraEditor.Stateless.RenderIcon");
}

#undef LOCTEXT_NAMESPACE
