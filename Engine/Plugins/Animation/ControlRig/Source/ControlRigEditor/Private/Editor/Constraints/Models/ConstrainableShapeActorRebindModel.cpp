// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstrainableShapeActorRebindModel.h"

#include "Containers/Map.h"
#include "ControlRigGizmoActor.h"
#include "Editor/Constraints/Data/Constrainable.h"
#include "Editor/Constraints/Data/ConstraintCreationMainOptionsObject.h"

namespace UE::ControlRigEditor
{
namespace RebindDetail
{
/** Collects the shape actors currently referenced by the options' child list and parent. */
static void CollectShapeActors(const FControlRig_ConstraintCreationMainOptions& InOptions, TArray<AControlRigShapeActor*>& OutShapeActors)
{
	const auto AddIfShapeActor = [&OutShapeActors](const FControlRig_Constrainable& InConstrainable)
	{
		if (AControlRigShapeActor* ShapeActor = Cast<AControlRigShapeActor>(InConstrainable.GetActor()))
		{
			OutShapeActors.Add(ShapeActor);
		}
	};

	for (const FControlRig_Constrainable& Child : InOptions.Child.Constrainables)
	{
		AddIfShapeActor(Child);
	}
	AddIfShapeActor(InOptions.Parent);
}

/**
 * Rebinds a constrainable to its replacement shape actor, preserving the socket. Returns false when there is no
 * replacement, signalling the caller to drop the (now stale) constrainable.
 */
static bool TryRebindConstrainable(FControlRig_Constrainable& InOutConstrainable, AControlRigShapeActor* InNewShapeActor)
{
	if (!InNewShapeActor)
	{
		return false;
	}

	InOutConstrainable.SetActor(InNewShapeActor);
	InOutConstrainable.SetObject(InNewShapeActor);
	return true;
}
}

FConstrainableShapeActorRebindModel::FConstrainableShapeActorRebindModel(UControlRig_ConstraintCreationMainOptionsObject* InOptionsObject)
	: Options(InOptionsObject)
{
	if (InOptionsObject)
	{
		InOptionsObject->OnChildrenChanged().AddRaw(this, &FConstrainableShapeActorRebindModel::RefreshTrackedActors);
		InOptionsObject->OnParentChanged().AddRaw(this, &FConstrainableShapeActorRebindModel::RefreshTrackedActors);
	}

	Tracker.OnShapeActorsReplaced().AddRaw(this, &FConstrainableShapeActorRebindModel::HandleShapeActorsReplaced);
}

FConstrainableShapeActorRebindModel::~FConstrainableShapeActorRebindModel()
{
	if (UControlRig_ConstraintCreationMainOptionsObject* OptionsObject = Options.Get())
	{
		OptionsObject->OnChildrenChanged().RemoveAll(this);
		OptionsObject->OnParentChanged().RemoveAll(this);
	}
}

void FConstrainableShapeActorRebindModel::RefreshTrackedActors()
{
	UControlRig_ConstraintCreationMainOptionsObject* OptionsObject = Options.Get();
	if (!OptionsObject)
	{
		return;
	}

	TArray<AControlRigShapeActor*> ShapeActors;
	RebindDetail::CollectShapeActors(OptionsObject->GetOptions(), ShapeActors);

	Tracker.ClearTrackedActors();
	Tracker.AppendTrackedActors(ShapeActors);
}

void FConstrainableShapeActorRebindModel::HandleShapeActorsReplaced(TConstArrayView<FControlRigShapeActorReplaceData> InReplaceData)
{
	UControlRig_ConstraintCreationMainOptionsObject* OptionsObject = Options.Get();
	if (!OptionsObject || InReplaceData.IsEmpty())
	{
		return;
	}

	TMap<FSoftObjectPath, AControlRigShapeActor*> NewByOldPath;
	NewByOldPath.Reserve(InReplaceData.Num());
	for (const FControlRigShapeActorReplaceData& Data : InReplaceData)
	{
		NewByOldPath.Add(Data.OldShapeActorPath, Data.NewShapeActor);
	}

	// Children: rebind tracked actors to their replacement, dropping those whose control no longer has a shape.
	TArray<FControlRig_Constrainable> NewChildren = OptionsObject->GetOptions().Child.Constrainables;
	NewChildren.RemoveAll([&NewByOldPath](FControlRig_Constrainable& InChild)
	{
		AControlRigShapeActor** NewShapeActor = NewByOldPath.Find(InChild.Actor.ToSoftObjectPath());
		return NewShapeActor && !RebindDetail::TryRebindConstrainable(InChild, *NewShapeActor);
	});

	// Parent: rebind or clear when it was a tracked shape actor that is now gone.
	FControlRig_Constrainable NewParent = OptionsObject->GetOptions().Parent;
	if (AControlRigShapeActor** NewParentShapeActor = NewByOldPath.Find(NewParent.Actor.ToSoftObjectPath()))
	{
		if (!RebindDetail::TryRebindConstrainable(NewParent, *NewParentShapeActor))
		{
			NewParent = FControlRig_Constrainable();
		}
	}

	OptionsObject->SetChildrenAndParent(MoveTemp(NewChildren), MoveTemp(NewParent));
}
}
