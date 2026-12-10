// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshPartitionToolsetSubsystem.h"
#include "EngineUtils.h"
#include "MeshPartition.h"
#include "MeshPartitionEditorComponent.h"
#include "MeshPartitionModifierComponent.h"		// MeshPartition::UModifierComponent
#include "MeshPartitionPreviewSection.h"		// MeshPartition::APreviewSection
#include "MeshPartitionRectangleGenerator.h"	// MeshPartition::FMegaMeshRectangleGenerator
#include "Editor.h"								// GEditor
#include "Kismet/KismetSystemLibrary.h"			// UKismetSystemLibrary::RaiseScriptError
#include "Misc/PackageName.h"					// FPackageName
#include "PackageSourceControlHelper.h"			// FPackageSourceControlHelper
#include "ScopedTransaction.h"					// FScopedTransaction

#include UE_INLINE_GENERATED_CPP_BY_NAME(MeshPartitionToolsetSubsystem)

namespace UE::MeshPartition
{
namespace MeshPartitionToolsetSubsystemLocals
{
/** @return The editor component of InMeshPartition, or nullptr (after raising a script error) if there is none. */
UMeshPartitionEditorComponent* GetEditorComponent(const TCHAR* InFunctionName, const AMeshPartition* InMeshPartition)
{
	if (!IsValid(InMeshPartition))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: MeshPartition is not valid."), InFunctionName));
		return nullptr;
	}

	UMeshPartitionEditorComponent* EditorComponent = Cast<UMeshPartitionEditorComponent>(InMeshPartition->GetMeshPartitionComponent());
	if (!EditorComponent)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: '%s' has no Mesh Partition editor component."), InFunctionName, *InMeshPartition->GetPathName()));
	}
	return EditorComponent;
}
} // namespace MeshPartitionToolsetSubsystemLocals

void UMeshPartitionToolsetSubsystem::Initialize(FSubsystemCollectionBase& InCollection)
{
	Super::Initialize(InCollection);

	check(IsInGameThread());
	ToolsetRegistration = MakeUnique<UE::Toolset::FToolsetRegistration>(UMeshPartitionToolsetSubsystem::StaticClass());
}

void UMeshPartitionToolsetSubsystem::Deinitialize()
{
	check(IsInGameThread());
	ToolsetRegistration.Reset();

	Super::Deinitialize();
}

UObject* UMeshPartitionToolsetSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UMeshPartitionToolsetSubsystem>() : nullptr;
}

UWorld* UMeshPartitionToolsetSubsystem::GetEditorWorld() const
{
	return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
}

AMeshPartition* UMeshPartitionToolsetSubsystem::CreateRectangleMeshPartition(
	FVector2D InMeshSize,
	FIntPoint InMeshResolution,
	FIntPoint InSectionsResolution,
	int32 InMaxTrianglesPerSection,
	FIntPoint InLocationVolumesResolution,
	const FTransform& InTransform,
	bool bInSaveAndUnload,
	AMeshPartition* InExistingMeshPartition)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UMeshPartitionToolsetSubsystem::CreateRectangleMeshPartition);

	auto ReportError = [](const FString& Message)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("CreateRectangleMeshPartition: %s"), *Message));
	};

	UWorld* World = GetEditorWorld();
	if (!World)
	{
		ReportError(TEXT("No valid editor world."));
		return nullptr;
	}

	if (InExistingMeshPartition)
	{
		if (!IsValid(InExistingMeshPartition))
		{
			ReportError(TEXT("ExistingMeshPartition is not valid."));
			return nullptr;
		}

		if (InExistingMeshPartition->GetWorld() != World)
		{
			ReportError(FString::Printf(TEXT("ExistingMeshPartition '%s' does not belong to world '%s'."), *InExistingMeshPartition->GetPathName(), *World->GetPathName()));
			return nullptr;
		}
	}

	if (InMeshSize.X <= 0. || InMeshSize.Y <= 0.)
	{
		ReportError(FString::Printf(TEXT("MeshSize must be positive (got %s)."), *InMeshSize.ToString()));
		return nullptr;
	}

	if (InMeshResolution.X <= 0 || InMeshResolution.Y <= 0)
	{
		ReportError(FString::Printf(TEXT("MeshResolution must be positive (got %s)."), *InMeshResolution.ToString()));
		return nullptr;
	}

	// Automatic section layout
	if (InSectionsResolution.X <= 0 || InSectionsResolution.Y <= 0)
	{
		InSectionsResolution = FRectangleGeneratorUtils::ComputeSectionResolution(InMeshResolution, InMaxTrianglesPerSection);
		if (InSectionsResolution.X <= 0 || InSectionsResolution.Y <= 0)
		{
			ReportError(FString::Printf(TEXT("Failed to compute a section layout (MaxTrianglesPerSection: %d)."), InMaxTrianglesPerSection));
			return nullptr;
		}
	}

	// Every section must contain at least one quad
	if (InSectionsResolution.X > InMeshResolution.X || InSectionsResolution.Y > InMeshResolution.Y)
	{
		ReportError(FString::Printf(TEXT("SectionsResolution %s exceeds MeshResolution %s."), *InSectionsResolution.ToString(), *InMeshResolution.ToString()));
		return nullptr;
	}

	if (bInSaveAndUnload)
	{
		if (!World->GetWorldPartition())
		{
			ReportError(TEXT("bSaveAndUnload requires a world partitioned level."));
			return nullptr;
		}

		if (FPackageName::IsTempPackage(World->GetPackage()->GetName()))
		{
			ReportError(TEXT("The current level must be saved before using bSaveAndUnload."));
			return nullptr;
		}
	}

	FMegaMeshRectangleGeneratorParams Params;
	Params.MeshResolution = InMeshResolution;
	Params.MeshSize = InMeshSize;
	Params.SectionsResolution = InSectionsResolution;
	Params.bSaveAndUnload = bInSaveAndUnload;
	Params.LocationVolumesResolution = InLocationVolumesResolution;

	FMegaMeshRectangleGenerator RectangleGenerator(Params, *World, InTransform, InExistingMeshPartition);

	bool bSucceeded = false;
	{
		// Save-and-unload writes packages and unloads actors, which isn't reversible by undo.
		// Skip the transaction and reset the undo buffer afterwards instead (we do this in the tools as well).
		TOptional<FScopedTransaction> Transaction;
		if (!bInSaveAndUnload)
		{
			Transaction.Emplace(NSLOCTEXT("MegaMeshEditorSubsystem", "CreateRectangleMeshPartitionTransaction", "Create Mesh Partition Rectangle"));
		}

		FPackageSourceControlHelper SourceControlHelper;
		bSucceeded = RectangleGenerator.Generate(&SourceControlHelper);
	}

	if (bInSaveAndUnload && GEditor)
	{
		GEditor->ResetTransaction(NSLOCTEXT("MegaMeshEditorSubsystem", "CreateRectangleMeshPartitionResetTransaction", "Create Mesh Partition Rectangle (Save and Unload)"));
	}

	if (!bSucceeded)
	{
		const FText& ErrorText = RectangleGenerator.GetErrorText();
		ReportError(FString::Printf(TEXT("Generation failed or was cancelled. %s"), *ErrorText.ToString()));
		return nullptr;
	}

	return InExistingMeshPartition ? InExistingMeshPartition : RectangleGenerator.GetMegaMesh();
}

TArray<UModifierComponent*> UMeshPartitionToolsetSubsystem::GetModifiersAffectingBounds(AMeshPartition* InMeshPartition, const TArray<FBox>& InBounds) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UMeshPartitionToolsetSubsystem::GetModifiersAffectingBounds);

	TArray<UModifierComponent*> Modifiers;
	if (const UMeshPartitionEditorComponent* EditorComponent = MeshPartitionToolsetSubsystemLocals::GetEditorComponent(TEXT("GetModifiersAffectingBounds"), InMeshPartition))
	{
		EditorComponent->GetModifiersAffectingBounds(Modifiers, InBounds);
	}
	return Modifiers;
}

bool UMeshPartitionToolsetSubsystem::IsModifierPreviewBuildPending(UModifierComponent* InModifier) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UMeshPartitionToolsetSubsystem::IsModifierPreviewBuildPending);

	if (!IsValid(InModifier))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("IsModifierPreviewBuildPending: Modifier is not valid."));
		return false;
	}

	// Check every partition: a change can also rebuild a partition the modifier is no longer assigned to.
	for (AMeshPartition* MeshPartition : TActorRange<AMeshPartition>(InModifier->GetWorld()))
	{
		const UMeshPartitionEditorComponent* EditorComponent = Cast<UMeshPartitionEditorComponent>(MeshPartition->GetMeshPartitionComponent());
		if (EditorComponent && EditorComponent->IsModifierParticipatingInActivePreviewSectionBuild(InModifier))
		{
			return true;
		}
	}

	return false;
}

} // namespace UE::MeshPartition
