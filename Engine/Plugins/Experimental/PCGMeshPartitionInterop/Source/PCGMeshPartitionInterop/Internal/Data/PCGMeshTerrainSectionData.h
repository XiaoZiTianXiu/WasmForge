// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGData.h"
#include "Data/Registry/PCGDataType.h"

#include "UObject/WeakObjectPtr.h"

#include "PCGMeshTerrainSectionData.generated.h"

class AActor;

namespace UE::MeshPartition
{

USTRUCT(meta = (PCG_DataTypeDisplayName = "Mesh Terrain Section"))
struct FPCGDataTypeInfoMeshTerrainSection : public FPCGDataTypeInfo
{
	GENERATED_BODY()

	PCG_DECLARE_TYPE_INFO()
};

/** Reference to a single mesh terrain section. */
UCLASS(MinimalAPI, BlueprintType, ClassGroup = (Procedural))
class UPCGMeshTerrainSectionData : public UPCGData
{
	GENERATED_BODY()

public:
	//~ Begin UPCGData interface
	PCG_ASSIGN_TYPE_INFO(FPCGDataTypeInfoMeshTerrainSection)
	virtual void AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const override;
	virtual UPCGData* DuplicateData(FPCGContext* Context, bool bInitializeMetadata = true) const override;
#if !NO_LOGGING
	virtual bool GetDescriptionString(const FPCGDescriptionParams& Params, FString* OutDescription) const override;
#endif // !NO_LOGGING
	//~ End UPCGData interface

	PCGMESHPARTITIONINTEROP_API AActor* GetSectionActor() const;
	void SetSectionActor(AActor* InSectionActor);

private:
	TWeakObjectPtr<AActor> SectionActor;
};

} // namespace UE::MeshPartition
