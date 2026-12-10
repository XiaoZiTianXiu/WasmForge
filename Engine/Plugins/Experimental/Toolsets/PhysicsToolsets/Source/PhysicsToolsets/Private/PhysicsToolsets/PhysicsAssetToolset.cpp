// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PhysicsToolsets/PhysicsAssetToolset.h"

#include "Editor.h"
#include "EditorAssetLibrary.h"
#include "Engine/SkeletalMesh.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "PhysicsAssetCreateBodyOptions.h"
#include "PhysicsAssetEditorSubsystem.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/ShapeElem.h"
#include "ToolsetRegistry/ToolsetLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PhysicsAssetToolset)

// ---------------------------------------------------------------------------
// File-local helpers
// ---------------------------------------------------------------------------

namespace
{
	EAngularConstraintMotion ToAngularMotion(EConstraintMotion Motion)
	{
		switch (Motion)
		{
		case EConstraintMotion::Limited: return ACM_Limited;
		case EConstraintMotion::Locked:  return ACM_Locked;
		default:                         return ACM_Free;
		}
	}

	EConstraintMotion FromAngularMotion(EAngularConstraintMotion Motion)
	{
		switch (Motion)
		{
		case ACM_Limited: return EConstraintMotion::Limited;
		case ACM_Locked:  return EConstraintMotion::Locked;
		default:          return EConstraintMotion::Free;
		}
	}

	EPhysicsShapeType FromAggShapeType(EAggCollisionShape::Type ShapeType)
	{
		switch (ShapeType)
		{
		case EAggCollisionShape::Sphere:              return EPhysicsShapeType::Sphere;
		case EAggCollisionShape::Sphyl:               return EPhysicsShapeType::Capsule;
		case EAggCollisionShape::Box:                 return EPhysicsShapeType::Box;
		case EAggCollisionShape::TaperedCapsule:      return EPhysicsShapeType::TaperedCapsule;
		// convex hulls, level sets and the skinned variants all land on Other, this toolset has
		// no way to describe or edit them so there is nothing to gain from telling them apart
		default:                                      return EPhysicsShapeType::Other;
		}
	}

	// every primitive type a body can hold, so that reading and name lookups cover all of them
	// and not just the three this toolset knows how to write
	constexpr EAggCollisionShape::Type AllShapeTypes[] =
	{
		EAggCollisionShape::Sphere,
		EAggCollisionShape::Sphyl,
		EAggCollisionShape::Box,
		EAggCollisionShape::TaperedCapsule,
		EAggCollisionShape::Convex,
		EAggCollisionShape::LevelSet,
		EAggCollisionShape::SkinnedLevelSet,
		EAggCollisionShape::MLLevelSet,
		EAggCollisionShape::SkinnedTriangleMesh,
	};

	// the subsystem reaches a primitive through GetShapeElement, which only knows these five
	// types. Asking it about a level set logs an error and hands back a null element, so the
	// name and the transform would come back empty rather than right - better not to ask
	constexpr bool HasShapeElement(EAggCollisionShape::Type ShapeType)
	{
		return ShapeType == EAggCollisionShape::Sphere
			|| ShapeType == EAggCollisionShape::Sphyl
			|| ShapeType == EAggCollisionShape::Box
			|| ShapeType == EAggCollisionShape::TaperedCapsule
			|| ShapeType == EAggCollisionShape::Convex;
	}

	/**
	 * Throw away the cooked collision data after the geometry of a body has changed.
	 * The subsystem marks the asset dirty and refreshes the editor but does not do this, so a
	 * body that already has cooked meshes would keep colliding with its old shape.
	 */
	void InvalidateCookedGeometry(UPhysicsAsset* PhysicsAsset)
	{
		if (PhysicsAsset)
		{
			PhysicsAsset->InvalidateAllPhysicsMeshes();
			PhysicsAsset->RefreshPhysicsAssetChange();
		}
	}
} // namespace

// ---------------------------------------------------------------------------
// Public API — shape primitives
// ---------------------------------------------------------------------------

UPhysicsAsset* UPhysicsAssetToolset::CreateFromMesh(
	const FString& MeshPath, bool bAssignToMesh)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return nullptr;
	}
	if (MeshPath.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("MeshPath cannot be empty."));
		return nullptr;
	}

	USkeletalMesh* Mesh = Cast<USkeletalMesh>(
		StaticLoadObject(USkeletalMesh::StaticClass(), nullptr, *MeshPath));
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("No skeletal mesh found at '%s'."), *MeshPath));
		return nullptr;
	}

	const FString PackageDir = FPackageName::GetLongPackagePath(MeshPath);
	const FString AssetName = FPackageName::GetShortName(MeshPath) + TEXT("_PhysicsAsset");
	const FString NewPackagePath = PackageDir / AssetName;

	if (!UToolsetLibrary::ValidateAssetPath(PackageDir))
	{
		return nullptr;
	}

	UPhysicsAsset* PhysicsAsset = Subsystem->CreatePhysicsAsset(NewPackagePath, Mesh);
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Failed to create physics asset at '%s'."), *NewPackagePath));
		return nullptr;
	}

	if (!Subsystem->CreateAllBodies(PhysicsAsset, Mesh, FPhysicsAssetCreateBodyOptions()))
	{
		// CreatePhysicsAsset already registered the asset, so leaving now would strand an empty
		// one at the output path and the next call would find it already there
		UEditorAssetLibrary::DeleteLoadedAsset(PhysicsAsset);

		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Failed to create bodies for '%s'."), *MeshPath));
		return nullptr;
	}

	// CreateAllBodies deliberately leaves the mesh alone, so the assignment is ours to make
	if (bAssignToMesh)
	{
		Mesh->Modify();
		Mesh->SetPhysicsAsset(PhysicsAsset);
		Mesh->MarkPackageDirty();
	}

	return PhysicsAsset;
}

TArray<FString> UPhysicsAssetToolset::GetBodyNames(UPhysicsAsset* PhysicsAsset)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return {};
	}
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("PhysicsAsset is null."));
		return {};
	}

	TArray<FString> Names;
	for (const FName& BoneName : Subsystem->GetAllBodyNames(PhysicsAsset))
	{
		Names.Add(BoneName.ToString());
	}
	return Names;
}

TArray<FPhysicsShapeInfo> UPhysicsAssetToolset::GetBodyShapes(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return {};
	}

	const int32 BodyIndex = FindBodyIndex(PhysicsAsset, BoneName);
	if (BodyIndex == INDEX_NONE)
	{
		return {};
	}

	TArray<FPhysicsShapeInfo> Shapes;

	// AggShapeType rather than ShapeType, so the engine side enum we iterate on does not read like
	// the EPhysicsShapeType we convert it into just below
	for (const EAggCollisionShape::Type AggShapeType : AllShapeTypes)
	{
		const int32 Count = Subsystem->GetPrimitiveCount(PhysicsAsset, BodyIndex, AggShapeType);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FPhysicsShapeInfo& Info = Shapes.AddDefaulted_GetRef();
			Info.ShapeType = FromAggShapeType(AggShapeType);

			if (!HasShapeElement(AggShapeType))
			{
				// a level set or one of its skinned variants. We cannot say anything about it
				// beyond the fact that it is there, which is still worth reporting so that the
				// caller does not think the body is emptier than it is
				continue;
			}

			Info.ShapeName =
				Subsystem->GetPrimitiveName(PhysicsAsset, BodyIndex, AggShapeType, Index).ToString();

			// the transform is the one thing every reachable primitive can answer, so start from
			// it and let the typed accessors below fill in the dimensions where they exist
			const FTransform Transform =
				Subsystem->GetPrimitiveTransform(PhysicsAsset, BodyIndex, AggShapeType, Index);
			Info.Center = Transform.GetLocation();
			Info.Rotation = Transform.Rotator();

			switch (AggShapeType)
			{
			case EAggCollisionShape::Sphere:
				Subsystem->GetSphereProperties(
					PhysicsAsset, BodyIndex, Index, Info.Center, Info.Radius);
				break;

			case EAggCollisionShape::Sphyl:
				Subsystem->GetCapsuleProperties(
					PhysicsAsset, BodyIndex, Index,
					Info.Center, Info.Rotation, Info.Radius, Info.Length);
				break;

			case EAggCollisionShape::Box:
				Subsystem->GetBoxProperties(
					PhysicsAsset, BodyIndex, Index,
					Info.Center, Info.Rotation, Info.ExtentX, Info.ExtentY, Info.ExtentZ);
				break;

			case EAggCollisionShape::TaperedCapsule:
				Subsystem->GetTaperedCapsuleProperties(
					PhysicsAsset, BodyIndex, Index,
					Info.Center, Info.Rotation, Info.Radius, Info.TaperedCapsuleFarRadius, Info.Length);
				break;

			default:
				// convex hulls, level sets and the skinned variants have no dimensions we can
				// describe here, the name, type and transform already set above is all we report
				break;
			}
		}
	}

	return Shapes;
}

void UPhysicsAssetToolset::SetSphere(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName,
	const FString& ShapeName, const FVector& Center, float Radius)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return;
	}

	const int32 BodyIndex = FindBodyIndexForShape(PhysicsAsset, BoneName, ShapeName);
	if (BodyIndex == INDEX_NONE)
	{
		return;
	}
	if (Radius <= 0.f)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Radius must be greater than zero."));
		return;
	}

	RemoveShapesByName(PhysicsAsset, BodyIndex, ShapeName);

	const int32 NewIndex = Subsystem->AddSphereToBody(PhysicsAsset, BodyIndex, Center, Radius);
	if (NewIndex != INDEX_NONE)
	{
		Subsystem->SetPrimitiveName(
			PhysicsAsset, BodyIndex, EAggCollisionShape::Sphere, NewIndex, FName(*ShapeName));
	}

	InvalidateCookedGeometry(PhysicsAsset);
}

void UPhysicsAssetToolset::SetCapsule(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName,
	const FString& ShapeName, const FVector& Center, const FRotator& Rotation,
	float Radius, float Length)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return;
	}

	const int32 BodyIndex = FindBodyIndexForShape(PhysicsAsset, BoneName, ShapeName);
	if (BodyIndex == INDEX_NONE)
	{
		return;
	}
	if (Radius <= 0.f)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Radius must be greater than zero."));
		return;
	}
	if (Length < 0.f)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Length must be non-negative."));
		return;
	}

	RemoveShapesByName(PhysicsAsset, BodyIndex, ShapeName);

	const int32 NewIndex =
		Subsystem->AddCapsuleToBody(PhysicsAsset, BodyIndex, Center, Rotation, Radius, Length);
	if (NewIndex != INDEX_NONE)
	{
		Subsystem->SetPrimitiveName(
			PhysicsAsset, BodyIndex, EAggCollisionShape::Sphyl, NewIndex, FName(*ShapeName));
	}

	InvalidateCookedGeometry(PhysicsAsset);
}

void UPhysicsAssetToolset::SetBox(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName,
	const FString& ShapeName, const FVector& Center, const FRotator& Rotation,
	float ExtentX, float ExtentY, float ExtentZ)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return;
	}

	const int32 BodyIndex = FindBodyIndexForShape(PhysicsAsset, BoneName, ShapeName);
	if (BodyIndex == INDEX_NONE)
	{
		return;
	}
	if (ExtentX <= 0.f || ExtentY <= 0.f || ExtentZ <= 0.f)
	{
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("ExtentX, ExtentY, and ExtentZ must all be greater than zero."));
		return;
	}

	RemoveShapesByName(PhysicsAsset, BodyIndex, ShapeName);

	const int32 NewIndex = Subsystem->AddBoxToBody(
		PhysicsAsset, BodyIndex, Center, Rotation, FVector(ExtentX, ExtentY, ExtentZ));
	if (NewIndex != INDEX_NONE)
	{
		Subsystem->SetPrimitiveName(
			PhysicsAsset, BodyIndex, EAggCollisionShape::Box, NewIndex, FName(*ShapeName));
	}

	InvalidateCookedGeometry(PhysicsAsset);
}

void UPhysicsAssetToolset::RemoveShape(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName, const FString& ShapeName)
{
	if (!GetSubsystem())
	{
		return;
	}

	const int32 BodyIndex = FindBodyIndexForShape(PhysicsAsset, BoneName, ShapeName);
	if (BodyIndex == INDEX_NONE)
	{
		return;
	}

	if (RemoveShapesByName(PhysicsAsset, BodyIndex, ShapeName) == 0)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(
				TEXT("No shape named '%s' found on body '%s'."), *ShapeName, *BoneName));
		return;
	}

	InvalidateCookedGeometry(PhysicsAsset);
}

// ---------------------------------------------------------------------------
// Public API — body CRUD
// ---------------------------------------------------------------------------

void UPhysicsAssetToolset::AddBody(UPhysicsAsset* PhysicsAsset, const FString& BoneName)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return;
	}
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("PhysicsAsset is null."));
		return;
	}
	if (BoneName.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("BoneName cannot be empty."));
		return;
	}
	if (Subsystem->FindBodyIndex(PhysicsAsset, FName(*BoneName)) != INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("A body for bone '%s' already exists."), *BoneName));
		return;
	}

	Subsystem->CreateEmptyBody(PhysicsAsset, FName(*BoneName));
}

void UPhysicsAssetToolset::RemoveBody(UPhysicsAsset* PhysicsAsset, const FString& BoneName)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return;
	}

	const int32 BodyIndex = FindBodyIndex(PhysicsAsset, BoneName);
	if (BodyIndex == INDEX_NONE)
	{
		return;
	}

	// DeleteBody also drops any constraint referencing the body
	Subsystem->DeleteBody(PhysicsAsset, BodyIndex);
}

// ---------------------------------------------------------------------------
// Public API — body properties
// ---------------------------------------------------------------------------

EBodyPhysicsMode UPhysicsAssetToolset::GetBodyPhysicsMode(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return EBodyPhysicsMode::Default;
	}

	const int32 BodyIndex = FindBodyIndex(PhysicsAsset, BoneName);
	if (BodyIndex == INDEX_NONE)
	{
		return EBodyPhysicsMode::Default;
	}

	switch (Subsystem->GetBodyPhysicsType(PhysicsAsset, BodyIndex))
	{
	case PhysType_Kinematic: return EBodyPhysicsMode::Kinematic;
	case PhysType_Simulated: return EBodyPhysicsMode::Simulated;
	default:                 return EBodyPhysicsMode::Default;
	}
}

void UPhysicsAssetToolset::SetBodyPhysicsMode(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName, EBodyPhysicsMode Mode)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return;
	}

	const int32 BodyIndex = FindBodyIndex(PhysicsAsset, BoneName);
	if (BodyIndex == INDEX_NONE)
	{
		return;
	}

	EPhysicsType PhysicsType = PhysType_Default;
	switch (Mode)
	{
	case EBodyPhysicsMode::Kinematic: PhysicsType = PhysType_Kinematic; break;
	case EBodyPhysicsMode::Simulated: PhysicsType = PhysType_Simulated; break;
	default:                          PhysicsType = PhysType_Default;   break;
	}

	Subsystem->SetBodyPhysicsType(PhysicsAsset, BodyIndex, PhysicsType);
}

float UPhysicsAssetToolset::GetBodyMassScale(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return -1.f;
	}

	const int32 BodyIndex = FindBodyIndex(PhysicsAsset, BoneName);
	if (BodyIndex == INDEX_NONE)
	{
		return -1.f;
	}

	return Subsystem->GetBodyMassScale(PhysicsAsset, BodyIndex);
}

void UPhysicsAssetToolset::SetBodyMassScale(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName, float MassScale)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return;
	}
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("PhysicsAsset is null."));
		return;
	}
	if (MassScale <= 0.f)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("MassScale must be greater than zero."));
		return;
	}

	const int32 BodyIndex = FindBodyIndex(PhysicsAsset, BoneName);
	if (BodyIndex == INDEX_NONE)
	{
		return;
	}

	Subsystem->SetBodyMassScale(PhysicsAsset, BodyIndex, MassScale);
}

// ---------------------------------------------------------------------------
// Public API — constraint CRUD
// ---------------------------------------------------------------------------

TArray<FPhysicsConstraintInfo> UPhysicsAssetToolset::GetConstraints(
	UPhysicsAsset* PhysicsAsset)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return {};
	}
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("PhysicsAsset is null."));
		return {};
	}

	const int32 Count = Subsystem->GetConstraintCount(PhysicsAsset);

	TArray<FPhysicsConstraintInfo> Result;
	Result.Reserve(FMath::Max(Count, 0));

	for (int32 Index = 0; Index < Count; ++Index)
	{
		FName Bone1Name;
		FName Bone2Name;
		Subsystem->GetConstraintBoneNames(PhysicsAsset, Index, Bone1Name, Bone2Name);

		TEnumAsByte<EAngularConstraintMotion> Swing1Motion;
		TEnumAsByte<EAngularConstraintMotion> Swing2Motion;
		TEnumAsByte<EAngularConstraintMotion> TwistMotion;
		Subsystem->GetConstraintAngularMotion(
			PhysicsAsset, Index, Swing1Motion, Swing2Motion, TwistMotion);

		float Swing1Limit = 0.f;
		float Swing2Limit = 0.f;
		float TwistLimit = 0.f;
		Subsystem->GetConstraintAngularLimits(
			PhysicsAsset, Index, Swing1Limit, Swing2Limit, TwistLimit);

		FPhysicsConstraintInfo& Info = Result.AddDefaulted_GetRef();
		Info.Bone1Name          = Bone1Name.ToString();
		Info.Bone2Name          = Bone2Name.ToString();
		Info.Swing1Motion       = FromAngularMotion(Swing1Motion);
		Info.Swing1LimitDegrees = Swing1Limit;
		Info.Swing2Motion       = FromAngularMotion(Swing2Motion);
		Info.Swing2LimitDegrees = Swing2Limit;
		Info.TwistMotion        = FromAngularMotion(TwistMotion);
		Info.TwistLimitDegrees  = TwistLimit;
	}

	return Result;
}

void UPhysicsAssetToolset::AddConstraint(
	UPhysicsAsset* PhysicsAsset, const FString& Bone1Name, const FString& Bone2Name)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return;
	}
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("PhysicsAsset is null."));
		return;
	}
	if (Bone1Name.IsEmpty() || Bone2Name.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Bone names cannot be empty."));
		return;
	}
	if (Subsystem->FindBodyIndex(PhysicsAsset, FName(*Bone1Name)) == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("No body found for bone '%s'."), *Bone1Name));
		return;
	}
	if (Subsystem->FindBodyIndex(PhysicsAsset, FName(*Bone2Name)) == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("No body found for bone '%s'."), *Bone2Name));
		return;
	}
	if (FindConstraintIndex(PhysicsAsset, Bone1Name, Bone2Name) != INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(
				TEXT("A constraint between '%s' and '%s' already exists."),
				*Bone1Name, *Bone2Name));
		return;
	}

	Subsystem->CreateConstraint(PhysicsAsset, FName(*Bone1Name), FName(*Bone2Name));
}

void UPhysicsAssetToolset::SetConstraintLimits(
	UPhysicsAsset* PhysicsAsset, FPhysicsConstraintInfo Info)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return;
	}
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("PhysicsAsset is null."));
		return;
	}

	const int32 ConstraintIndex =
		FindConstraintIndex(PhysicsAsset, Info.Bone1Name, Info.Bone2Name);
	if (ConstraintIndex == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(
				TEXT("No constraint found between '%s' and '%s'."),
				*Info.Bone1Name, *Info.Bone2Name));
		return;
	}

	// order matters here, SetConstraintAngularLimits forces every axis to ACM_Limited, so the
	// motion has to be applied after it or a Free or Locked axis would come back as Limited
	Subsystem->SetConstraintAngularLimits(
		PhysicsAsset, ConstraintIndex,
		Info.Swing1LimitDegrees, Info.Swing2LimitDegrees, Info.TwistLimitDegrees);

	Subsystem->SetConstraintAngularMotion(
		PhysicsAsset, ConstraintIndex,
		ToAngularMotion(Info.Swing1Motion),
		ToAngularMotion(Info.Swing2Motion),
		ToAngularMotion(Info.TwistMotion));
}

void UPhysicsAssetToolset::RemoveConstraint(
	UPhysicsAsset* PhysicsAsset, const FString& Bone1Name, const FString& Bone2Name)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return;
	}
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("PhysicsAsset is null."));
		return;
	}

	const int32 ConstraintIndex = FindConstraintIndex(PhysicsAsset, Bone1Name, Bone2Name);
	if (ConstraintIndex == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(
				TEXT("No constraint found between '%s' and '%s'."),
				*Bone1Name, *Bone2Name));
		return;
	}

	Subsystem->DeleteConstraint(PhysicsAsset, ConstraintIndex);
}

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

UPhysicsAssetEditorSubsystem* UPhysicsAssetToolset::GetSubsystem()
{
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("The physics asset editor subsystem is not available."));
		return nullptr;
	}

	// UnrealEd only loads PhysicsAssetEditor once something opens a physics asset, so in a fresh
	// editor the subsystem does not exist yet and every call through here would hand back null
	// make sure we load the module ourselves instead of asking the caller to open an asset first
	FModuleManager::Get().LoadModule(TEXT("PhysicsAssetEditor"));

	UPhysicsAssetEditorSubsystem* Subsystem =
		GEditor->GetEditorSubsystem<UPhysicsAssetEditorSubsystem>();
	if (!Subsystem)
	{
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("The physics asset editor subsystem is not available."));
	}
	return Subsystem;
}

int32 UPhysicsAssetToolset::FindBodyIndex(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return INDEX_NONE;
	}
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("PhysicsAsset is null."));
		return INDEX_NONE;
	}

	const int32 BodyIndex = Subsystem->FindBodyIndex(PhysicsAsset, FName(*BoneName));
	if (BodyIndex == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("No body found for bone '%s'."), *BoneName));
	}
	return BodyIndex;
}

int32 UPhysicsAssetToolset::FindBodyIndexForShape(
	UPhysicsAsset* PhysicsAsset, const FString& BoneName, const FString& ShapeName)
{
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("PhysicsAsset is null."));
		return INDEX_NONE;
	}
	if (ShapeName.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ShapeName cannot be empty."));
		return INDEX_NONE;
	}
	return FindBodyIndex(PhysicsAsset, BoneName);
}

int32 UPhysicsAssetToolset::RemoveShapesByName(
	UPhysicsAsset* PhysicsAsset, int32 BodyIndex, const FString& ShapeName)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return 0;
	}

	const FName Name(*ShapeName);
	int32 NumRemoved = 0;

	for (const EAggCollisionShape::Type ShapeType : AllShapeTypes)
	{
		// a level set has no reachable name, so it can never match and asking would only log
		if (!HasShapeElement(ShapeType))
		{
			continue;
		}

		// walk backwards, deleting a primitive shifts every index after it down by one
		const int32 Count = Subsystem->GetPrimitiveCount(PhysicsAsset, BodyIndex, ShapeType);
		for (int32 Index = Count - 1; Index >= 0; --Index)
		{
			if (Subsystem->GetPrimitiveName(PhysicsAsset, BodyIndex, ShapeType, Index) != Name)
			{
				continue;
			}
			if (Subsystem->DeletePrimitive(PhysicsAsset, BodyIndex, ShapeType, Index))
			{
				++NumRemoved;
			}
		}
	}

	return NumRemoved;
}

int32 UPhysicsAssetToolset::FindConstraintIndex(
	UPhysicsAsset* PhysicsAsset, const FString& Bone1Name, const FString& Bone2Name)
{
	UPhysicsAssetEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		return INDEX_NONE;
	}

	const FName Name1(*Bone1Name);
	const FName Name2(*Bone2Name);

	const int32 Index = Subsystem->FindConstraintByBoneNames(PhysicsAsset, Name1, Name2);
	if (Index != INDEX_NONE)
	{
		return Index;
	}
	return Subsystem->FindConstraintByBoneNames(PhysicsAsset, Name2, Name1);
}
