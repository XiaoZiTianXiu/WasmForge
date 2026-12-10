// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Validation/DisplayClusterConfigurationValidator_Projection.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Blueprints/DisplayClusterBlueprintGeneratedClass.h"
#include "Components/ActorComponent.h"
#include "Containers/DisplayClusterWarpContainers.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterProjectionStrings.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "GameFramework/Actor.h"
#include "IDisplayClusterProjection.h"
#include "IDisplayClusterWarp.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Misc/DisplayClusterHelpers.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "DCCfgValidator_Projection"

namespace UE::DisplayClusterConfigurator::ProjectionValidation
{
	/** The deprecated policy type that is redirected to 'mesh' when a config is loaded (FDisplayClusterConfigurationUtils::RedirectSimpleToMeshPolicy) */
	static constexpr const TCHAR* SimplePolicyType = TEXT("simple");

	/** Parameter key of the 'simple' policy that names its screen component */
	static constexpr const TCHAR* SimpleScreenKey = TEXT("screen");

	/** Parameter keys that name a component of the Blueprint, per policy type */
	static TArray<const TCHAR*> GetComponentKeys(const FString& PolicyType)
	{
		using namespace DisplayClusterProjectionStrings;

		if (PolicyType.Equals(projection::Mesh, ESearchCase::IgnoreCase))
		{
			return { cfg::mesh::Component };
		}
		if (PolicyType.Equals(projection::Camera, ESearchCase::IgnoreCase))
		{
			return { cfg::camera::Component };
		}
		if (PolicyType.Equals(projection::MPCDI, ESearchCase::IgnoreCase))
		{
			return { cfg::mpcdi::Component, cfg::mpcdi::Origin };
		}
		if (PolicyType.Equals(projection::EasyBlend, ESearchCase::IgnoreCase))
		{
			return { cfg::easyblend::Origin };
		}
		if (PolicyType.Equals(projection::VIOSO, ESearchCase::IgnoreCase))
		{
			return { cfg::VIOSO::Origin };
		}
		if (PolicyType.Equals(projection::Domeprojection, ESearchCase::IgnoreCase))
		{
			return { cfg::domeprojection::Origin };
		}

		return {};
	}

	/** Parameter keys that name a file, per policy type */
	static TArray<const TCHAR*> GetFileKeys(const FString& PolicyType)
	{
		using namespace DisplayClusterProjectionStrings;

		if (PolicyType.Equals(projection::MPCDI, ESearchCase::IgnoreCase))
		{
			return { cfg::mpcdi::File, cfg::mpcdi::FilePFM, cfg::mpcdi::FileAlpha, cfg::mpcdi::FileBeta };
		}
		if (PolicyType.Equals(projection::EasyBlend, ESearchCase::IgnoreCase))
		{
			return { cfg::easyblend::File };
		}
		if (PolicyType.Equals(projection::VIOSO, ESearchCase::IgnoreCase))
		{
			return { cfg::VIOSO::File, cfg::VIOSO::INIFile };
		}
		if (PolicyType.Equals(projection::Domeprojection, ESearchCase::IgnoreCase))
		{
			return { cfg::domeprojection::File };
		}

		return {};
	}

	/** Non-empty, trimmed value of a policy parameter, or an empty string */
	static FString GetParameter(const FDisplayClusterConfigurationProjection& Policy, const TCHAR* Key)
	{
		const FString* Value = Policy.Parameters.Find(Key);
		return Value ? Value->TrimStartAndEnd() : FString();
	}

	/** Full path of a file named by a policy parameter, resolved like the projection policies do; empty if it doesn't exist */
	static FString ResolveFile(const FString& FileParameter)
	{
		const FString FullPath = DisplayClusterHelpers::filesystem::GetFullPathForConfigResource(FileParameter);
		return (!FullPath.IsEmpty() && FPaths::FileExists(FullPath)) ? FullPath : FString();
	}
}


UDisplayClusterConfigurationValidator::EValidationPhase UDisplayClusterConfigurationValidator_Projection::GetValidationPhase() const
{
	return EValidationPhase::Default;
}

FText UDisplayClusterConfigurationValidator_Projection::GetValidatorName() const
{
	return LOCTEXT("Validator_Name", "Projection");
}

void UDisplayClusterConfigurationValidator_Projection::Validate(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
{
	check(IsValid(DCBlueprint));
	check(IsValid(ConfigData));

	if (!IsValid(ConfigData->Cluster))
	{
		LogMissingObject(GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, Cluster));
		return;
	}

	TArray<FString> SupportedTypes;
	IDisplayClusterProjection::Get().GetSupportedProjectionTypes(SupportedTypes);
	SupportedTypes.Sort();

	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& ClusterNode : ConfigData->Cluster->Nodes)
	{
		if (ClusterNode.Key.IsEmpty() || !IsValid(ClusterNode.Value))
		{
			continue;
		}

		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : ClusterNode.Value->Viewports)
		{
			if (Viewport.Key.IsEmpty() || !IsValid(Viewport.Value))
			{
				continue;
			}

			Validate_Viewport(DCBlueprint, Viewport.Value, SupportedTypes);
		}
	}
}

void UDisplayClusterConfigurationValidator_Projection::Validate_Viewport(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationViewport* Viewport, const TArray<FString>& SupportedTypes)
{
	using namespace UE::DisplayClusterConfigurator::ProjectionValidation;
	using namespace DisplayClusterProjectionStrings;

	const FDisplayClusterConfigurationProjection& Policy = Viewport->ProjectionPolicy;
	const FString PolicyType = Policy.Type.TrimStartAndEnd();

	// An empty type is reported by the cluster validator
	if (PolicyType.IsEmpty())
	{
		return;
	}

	TArray<const TCHAR*> ComponentKeys;
	if (PolicyType.Equals(SimplePolicyType, ESearchCase::IgnoreCase))
	{
		GetCompilerResults().Warning(
			*LOCTEXT("Result_SimplePolicy", "Viewport @@ uses the deprecated 'simple' projection policy, which is redirected to 'mesh' when the config is loaded. Use 'mesh' with the mesh_component parameter.").ToString(),
			Viewport);

		ComponentKeys = { SimpleScreenKey };
	}
	else
	{
		const bool bIsSupported = SupportedTypes.ContainsByPredicate([&PolicyType](const FString& SupportedType)
			{
				return SupportedType.Equals(PolicyType, ESearchCase::IgnoreCase);
			});

		if (!bIsSupported)
		{
			const FText Message = FText::Format(
				LOCTEXT("Result_UnknownPolicyType", "Viewport @@ uses unknown projection policy type '{0}'. Registered types: {1}."),
				FText::FromString(PolicyType),
				FText::FromString(FString::Join(SupportedTypes, TEXT(", "))));

			GetCompilerResults().Error(*Message.ToString(), Viewport);
			return;
		}

		ComponentKeys = GetComponentKeys(PolicyType);
	}

	// Components named by the policy parameters
	for (const TCHAR* ComponentKey : ComponentKeys)
	{
		const FString ComponentName = GetParameter(Policy, ComponentKey);
		if (!ComponentName.IsEmpty() && !DoesComponentExist(DCBlueprint, ComponentName))
		{
			const FText Message = FText::Format(
				LOCTEXT("Result_ComponentNotFound", "Projection policy parameter '{0}' of viewport @@ names component '{1}', which this nDisplay config doesn't have."),
				FText::FromString(FString(ComponentKey)),
				FText::FromString(ComponentName));

			GetCompilerResults().Error(*Message.ToString(), Viewport);
		}
	}

	// Files named by the policy parameters. A warning: calibration files may exist only on the render nodes.
	for (const TCHAR* FileKey : GetFileKeys(PolicyType))
	{
		const FString FileParameter = GetParameter(Policy, FileKey);
		if (!FileParameter.IsEmpty() && ResolveFile(FileParameter).IsEmpty())
		{
			const FText Message = FText::Format(
				LOCTEXT("Result_FileNotFound", "Projection policy parameter '{0}' of viewport @@ names file '{1}', which doesn't exist on this machine."),
				FText::FromString(FString(FileKey)),
				FText::FromString(FileParameter));

			GetCompilerResults().Warning(*Message.ToString(), Viewport);
		}
	}

	// MPCDI buffer and region
	if (PolicyType.Equals(projection::MPCDI, ESearchCase::IgnoreCase))
	{
		const FString MPCDIFile = ResolveFile(GetParameter(Policy, cfg::mpcdi::File));
		const FString BufferId = GetParameter(Policy, cfg::mpcdi::Buffer);
		const FString RegionId = GetParameter(Policy, cfg::mpcdi::Region);

		if (!MPCDIFile.IsEmpty() && (!BufferId.IsEmpty() || !RegionId.IsEmpty()))
		{
			TMap<FString, TMap<FString, FDisplayClusterWarpMPCDIAttributes>> MPCDIStructure;
			if (!IDisplayClusterWarp::Get().ReadMPCDFileStructure(MPCDIFile, MPCDIStructure))
			{
				const FText Message = FText::Format(
					LOCTEXT("Result_MPCDIUnreadable", "The MPCDI file '{0}' of viewport @@ can't be read."),
					FText::FromString(MPCDIFile));

				GetCompilerResults().Error(*Message.ToString(), Viewport);
			}
			else
			{
				// Buffer and region ids are matched case-insensitively, as the MPCDI loader does
				const TMap<FString, FDisplayClusterWarpMPCDIAttributes>* Regions = MPCDIStructure.Find(BufferId);
				if (Regions == nullptr || !Regions->Contains(RegionId))
				{
					const FText Message = FText::Format(
						LOCTEXT("Result_MPCDIRegionNotFound", "Viewport @@ uses MPCDI buffer '{0}' region '{1}', which the file '{2}' doesn't have."),
						FText::FromString(BufferId),
						FText::FromString(RegionId),
						FText::FromString(MPCDIFile));

					GetCompilerResults().Error(*Message.ToString(), Viewport);
				}
			}
		}
	}
}

bool UDisplayClusterConfigurationValidator_Projection::DoesComponentExist(const UDisplayClusterBlueprint* DCBlueprint, const FString& ComponentName)
{
	const FName Name(*ComponentName);

	// Components added in this Blueprint or a parent Blueprint
	UBlueprintGeneratedClass* GeneratedClass = DCBlueprint->GetGeneratedClass();
	for (UBlueprintGeneratedClass* Class = GeneratedClass; Class != nullptr; Class = Cast<UBlueprintGeneratedClass>(Class->GetSuperClass()))
	{
		if (Class->SimpleConstructionScript != nullptr && Class->SimpleConstructionScript->FindSCSNode(Name) != nullptr)
		{
			return true;
		}
	}

	if (DCBlueprint->SimpleConstructionScript != nullptr && DCBlueprint->SimpleConstructionScript->FindSCSNode(Name) != nullptr)
	{
		return true;
	}

	// Native components of the root actor class
	const UClass* ActorClass = GeneratedClass ? static_cast<const UClass*>(GeneratedClass) : DCBlueprint->ParentClass.Get();
	const AActor* DefaultActor = ActorClass ? Cast<AActor>(ActorClass->GetDefaultObject(false)) : nullptr;
	if (DefaultActor != nullptr)
	{
		for (const UActorComponent* Component : DefaultActor->GetComponents())
		{
			if (Component != nullptr && Component->GetFName() == Name)
			{
				return true;
			}
		}
	}

	return false;
}

#undef LOCTEXT_NAMESPACE
