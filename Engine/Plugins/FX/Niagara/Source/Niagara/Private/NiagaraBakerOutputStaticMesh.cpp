// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraBakerOutputStaticMesh.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraBakerOutputStaticMesh)

bool UNiagaraBakerOutputStaticMesh::Equals(const UNiagaraBakerOutput& OtherBase) const
{
	const UNiagaraBakerOutputStaticMesh& Other = *CastChecked<UNiagaraBakerOutputStaticMesh>(&OtherBase);
	return
		Super::Equals(Other);
}

#if WITH_EDITOR
FString UNiagaraBakerOutputStaticMesh::MakeOutputName() const
{
	return FString::Printf(TEXT("StaticMesh_%d"), GetFName().GetNumber());
}
#endif

#if WITH_EDITORONLY_DATA
void UNiagaraBakerOutputStaticMesh::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

}
#endif

