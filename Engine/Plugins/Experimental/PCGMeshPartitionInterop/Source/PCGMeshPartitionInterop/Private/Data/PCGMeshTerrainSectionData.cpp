// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Data/PCGMeshTerrainSectionData.h"

#include "PCGContext.h"

#include "GameFramework/Actor.h"
#include "Misc/StringBuilder.h"
#include "Serialization/ArchiveCrc32.h"

namespace UE::MeshPartition
{

PCG_DEFINE_TYPE_INFO(FPCGDataTypeInfoMeshTerrainSection, UPCGMeshTerrainSectionData)

AActor* UPCGMeshTerrainSectionData::GetSectionActor() const
{
	return SectionActor.Get();
}

void UPCGMeshTerrainSectionData::SetSectionActor(AActor* InSectionActor)
{
	SectionActor = InSectionActor;
}

void UPCGMeshTerrainSectionData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);

	// This data does not have a bespoke CRC implementation so just use a global unique data CRC.
	AddUIDToCrc(Ar);
}

UPCGData* UPCGMeshTerrainSectionData::DuplicateData(FPCGContext* Context, bool bInitializeMetadata) const
{
	UPCGMeshTerrainSectionData* NewData = FPCGContext::NewObject_AnyThread<UPCGMeshTerrainSectionData>(Context);
	NewData->SectionActor = SectionActor;
	return NewData;
}

#if !NO_LOGGING
bool UPCGMeshTerrainSectionData::GetDescriptionString(const FPCGDescriptionParams& Params, FString* OutDescription) const
{
	if (!OutDescription)
	{
		return true;
	}

	TStringBuilder<512> Description;
	Description.Appendf(TEXT("%s (Type: %s)"), *GetName(), *GetClass()->GetName());

	if (const AActor* Actor = GetSectionActor())
	{
		Description.Appendf(TEXT("\n  Section Actor: %s  (%s)"), *Actor->GetActorNameOrLabel(), *Actor->GetPathName());
	}
	else
	{
		Description.Append(TEXT("\n  Section Actor: None"));
	}

	*OutDescription = Description.ToString();
	return true;
}
#endif // !NO_LOGGING

} // namespace UE::MeshPartition
