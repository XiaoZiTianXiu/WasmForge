// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/LODActor.h"
#include "HLODProxyMesh.generated.h"

class UStaticMesh;

/** A mesh proxy entry */
USTRUCT()
struct FHLODProxyMesh
{
	GENERATED_BODY()

	FHLODProxyMesh();

#if WITH_EDITOR
	FHLODProxyMesh(UStaticMesh* InStaticMesh, const FName& InKey);

	FHLODProxyMesh(ALODActor* InLODActor, UStaticMesh* InStaticMesh, const FName& InKey);
	
	bool operator==(const FHLODProxyMesh& InHLODProxyMesh) const;
#endif

	/** Get the mesh for this proxy mesh */
	const UStaticMesh* GetStaticMesh() const;

	/** Get the actor for this proxy mesh */
	const TSoftObjectPtr<ALODActor>& GetLODActor() const;

	/** Get the key for this proxy mesh */
	const FName& GetKey() const;

	/**
	 * Migrate the deprecated TLazyObjectPtr LODActor reference to the TSoftObjectPtr LODActorRef.
	 * Called from UHLODProxy::PostLoad. Returns true on a successful migration or if no migration is needed.
	 */
	bool TryMigrateLazyLODActorToSoftPath();

private:
	/** The ALODActor that we were generated from */
	UPROPERTY()
	TSoftObjectPtr<ALODActor> LODActorRef;

	/** The ALODActor that we were generated from - deprecated, use LODActorRef */
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	UPROPERTY()
	TLazyObjectPtr<ALODActor> LODActor_DEPRECATED;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	/** The mesh used to display this proxy */
	UPROPERTY(VisibleAnywhere, Category = "Proxy Mesh")
	TObjectPtr<UStaticMesh> StaticMesh;

	/** The key generated from an ALODActor. If this differs from that generated from the ALODActor, then the mesh needs regenerating. */
	UPROPERTY(VisibleAnywhere, Category = "Proxy Mesh")
	FName Key;
};
