// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SocketPickingView.h"

#include "Editor/Constraints/Data/Constrainable.h"
#include "Editor/Constraints/ViewModels/Creation/ActorPickingViewModel.h"
#include "Editor/Constraints/Views/Picking/PickingUtils.h"
#include "GameFramework/Actor.h"

namespace UE::ControlRigEditor
{
FSocketPickingView::FSocketPickingView(const TSharedRef<FActorPickingViewModel>& InActorPickingViewModel)
	: ActorPickingViewModel(InActorPickingViewModel)
{
	ActorPickingViewModel->OnRequestPickSocket().AddRaw(this, &FSocketPickingView::OnRequestPickSocket);
}

FSocketPickingView::~FSocketPickingView()
{
	ActorPickingViewModel->OnRequestPickSocket().RemoveAll(this);
}

void FSocketPickingView::OnRequestPickSocket(const FRequestPickSocketArgs& InArgs) const
{
	AActor* Actor = InArgs.Actor.Get();
	if (!Actor)
	{
		return;
	}

	// Open the chooser only when the actor exposes sockets; otherwise report the whole actor so the target is still set.
	if (!PickingUtils::OpenSocketChooserIfActorHasSockets(Actor, InArgs.OnPicked))
	{
		FConstrainable Target;
		Target.Actor = Actor;
		Target.Object = Actor;
		InArgs.OnPicked.ExecuteIfBound(Target);
	}
}
}
