// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMObjectVersion.h"
#include "RigVMCore/RigVMObjectArchive.h"
#include "RigVMVariant.h"
#include "Templates/Casts.h"
#include "UObject/SoftObjectPath.h"
#include "RigVMGraphFunctionIdentifier.generated.h"

#define UE_API RIGVM_API

class IRigVMGraphFunctionHost;
class URigVMLibraryNode;
class URigVMCollapseNode;
class URigVMFunctionReferenceNode;
class URigVMBlueprint;
class URigVMCompiler;
class IRigVMClientHost;
struct FRigVMClient;
struct FRigVMGraphFunctionStore;

USTRUCT(BlueprintType)
struct FRigVMGraphFunctionIdentifier
{
	GENERATED_BODY()

private:
	// Superseded by LibraryNodePath; kept so assets that stored it can be upgraded on load.
	UPROPERTY(meta=(DeprecatedProperty))
	FSoftObjectPath LibraryNode_DEPRECATED;

	// Stable identity across renames. Authoritative when valid; equality/hashing route through GetGuid(),
	// which falls back to a deterministic Guid when this is unset. External callers must use GetGuid().
	UPROPERTY(VisibleAnywhere, Category=FunctionIdentifier)
	FGuid Guid;

	// Stored library-node path. Runtime access is Guid-keyed via URigVMBuildData; this value is only
	// consulted by the load-time bootstrap, save-time refresh, and recovery. Read by value (no mutable
	// lazy-fill) so equality/hashing stay const and thread-safe.
	UPROPERTY(VisibleAnywhere, Category=FunctionIdentifier)
	FString LibraryNodePath;

	// Stored host path (e.g. the owning RigVMBlueprintGeneratedClass). Runtime identity is now the Guid.
	UPROPERTY(VisibleAnywhere, Category=FunctionIdentifier)
	FSoftObjectPath HostObject;

public:

	FRigVMGraphFunctionIdentifier()
		: LibraryNodePath(FString()), HostObject(nullptr) {}

	FRigVMGraphFunctionIdentifier(FSoftObjectPath InHostObject, FString InLibraryNodePath)
		: LibraryNodePath(InLibraryNodePath), HostObject(InHostObject) {}

	// Construct with an explicit identity Guid, for callers that already hold the authoritative value.
	// (The path-only constructor above leaves the Guid invalid, so GetGuid() derives it deterministically.)
	FRigVMGraphFunctionIdentifier(FSoftObjectPath InHostObject, FString InLibraryNodePath, const FGuid& InGuid)
		: Guid(InGuid), LibraryNodePath(InLibraryNodePath), HostObject(InHostObject) {}

	// Identity that == and GetTypeHash route through: stored Guid if valid, else the deterministic Guid the
	// paths hash to (same value the load-time stamp writes, so the hash bucket survives stamping), else invalid.
	// Not memoised — caching would break the const/thread-safe contract == and GetTypeHash rely on.
	FGuid GetGuid() const
	{
		if (Guid.IsValid())
		{
			return Guid;
		}
		if (HostObject.IsNull() || !HasAnyStoredLibraryNodePath())
		{
			return FGuid();
		}
		return FGuid::NewDeterministicGuid(GetDeterministicGuidSourceString());
	}

	// Guid-primary hash: stable across stamping, since the unstamped form falls back to the same deterministic Guid.
	friend uint32 GetTypeHash(const FRigVMGraphFunctionIdentifier& Pointer)
	{
		return GetTypeHash(Pointer.GetGuid());
	}

	// Equality is GetGuid() equality. Two identity-less identifiers both yield an invalid Guid and
	// compare equal — callers needing to distinguish "empty" from "matching" must pre-check IsValid().
	bool operator==(const FRigVMGraphFunctionIdentifier& Other) const
	{
		return GetGuid() == Other.GetGuid();
	}

	// Valid == carries identity (GetGuid().IsValid()) AND, if a library-node path is stored, that path
	// is consistent with the host package. A move/duplicate that remapped the host but not the FString
	// path names different assets and is treated as corrupt; a Guid-only identifier has no path to be
	// inconsistent and stays valid.
	bool IsValid() const
	{
		return GetGuid().IsValid() && (!HasAnyStoredLibraryNodePath() || HasConsistentSavedPaths());
	}

	// Trailing node name from the stored library-node path (e.g. "/Game/Foo.Bar:Func" -> "Func"), or
	// empty when no path is stored. NOT gated on IsValid(): emptiness means "no stored path", never
	// "invalid", so check IsValid() separately. For a display-ready name use URigVMBuildData instead.
	FString GetFunctionName() const
	{
		const FString Path = GetStoredLibraryNodePath();
		if (!Path.IsEmpty())
		{
			FString NodeName;
			if(Path.Split(TEXT("."), nullptr, &NodeName, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
			{
				return NodeName;
			}
		}
		return FString();
	}

	// FName wrapper around GetFunctionName(); NAME_None when no path is stored.
	FName GetFunctionFName() const
	{
		const FString Name = GetFunctionName();
		if (Name.IsEmpty())
		{
			return NAME_None;
		}
		return *Name;
	}

	// External callers interact through these focused queries; the raw stored-path fields stay private.

	// Resolves the stored host path to a live host (TryLoad only if bLoadIfNecessary); null if it
	// doesn't resolve or isn't a host. The BP-vs-BPI outer-chain fallback is the caller's job.
	UE_API IRigVMGraphFunctionHost* ResolveHost(bool bLoadIfNecessary) const;

	// Resolves the stored library-node path to a live URigVMLibraryNode (same load policy as ResolveHost).
	// Templated so the Cast instantiates at the call site — URigVMLibraryNode lives in RigVMDeveloper,
	// avoiding a cross-module include cycle.
	template <typename T = URigVMLibraryNode>
	T* ResolveLibraryNode(bool bLoadIfNecessary) const
	{
		const FSoftObjectPath NodePath = FSoftObjectPath(GetLibraryNodePathString());
		UObject* NodeObj = NodePath.ResolveObject();
		if (!NodeObj && bLoadIfNecessary)
		{
			NodeObj = NodePath.TryLoad();
		}
		return Cast<T>(NodeObj);
	}

	// Path-shaped queries against the host path. Prefer the live host path, falling back to the stored one.
	UE_API FName GetHostPackageName() const;
	UE_API FSoftObjectPath GetHostPath() const;

	// Path-shaped queries against the library-node path.
	UE_API FString GetLibraryNodePackagePath() const;
	UE_API FString GetLibraryNodePathString() const;
	UE_API FSoftObjectPath GetLibraryNodePath() const;

	// Deprecated shim; use GetLibraryNodePath(), which returns the same FSoftObjectPath.
	UE_DEPRECATED(5.8, "Use GetLibraryNodePath().")
	FSoftObjectPath GetNodeSoftPath() const { return GetLibraryNodePath(); }

#if WITH_EDITOR
	UE_API FAssetData GetAssetData() const;
#endif

	RIGVM_API friend FArchive& operator<<(FArchive& Ar, FRigVMGraphFunctionIdentifier& Data);

	UE_API bool IsVariant() const;
	UE_API TArray<FRigVMVariantRef> GetVariants(bool bIncludeSelf = false) const;
	UE_API TArray<FRigVMGraphFunctionIdentifier> GetVariantIdentifiers(bool bIncludeSelf = false) const;
	UE_API bool IsVariantOf(const FRigVMGraphFunctionIdentifier& InOther) const;

	// Types permitted to stamp the private identity; each writes through the static writers below,
	// never the fields directly (URigVMBuildData recovery, URigVMLibraryNode construction,
	// URigVMCollapseNode identity, URigVMFunctionReferenceNode re-stamp, URigVMBlueprint duplication,
	// IRigVMClientHost remap, FRigVMClient load-time patch, FRigVMGraphFunctionStore path repair).
	friend class URigVMBuildData;
	friend class URigVMLibraryNode;
	friend class URigVMCollapseNode;
	friend class URigVMFunctionReferenceNode;
	friend class URigVMBlueprint;
	friend class IRigVMClientHost;
	friend struct FRigVMClient;
	friend struct FRigVMGraphFunctionStore;

	// Read-only access to GetDeterministicGuidSourceString: compiler diagnostic, plus tests asserting the formula.
	friend class URigVMCompiler;
	friend class FControlRigGuidForFunctionsLegacyAssetLoad;
	friend class FRigVMFunctionTestGuidForFunctionsNewFunctionRandomGuid;
	friend class FRigVMFunctionTestGuidForFunctionsIdentifierGuidPrimaryEquality;

	
private:

	// True when the stored paths are mutually consistent: the node path must carry a subpath, and its
	// package (if any) must name the same asset as the host. They diverge only on corrupt data — an
	// asset moved/duplicated so the host was fixed up but the FString node path was not.
	bool HasConsistentSavedPaths() const
	{
		const FSoftObjectPath NodePath(GetStoredLibraryNodePath());
		if (NodePath.GetSubPathString().IsEmpty())
		{
			return false;
		}
		const FString NodePkg = NodePath.GetLongPackageName();
		const FString HostPkg = HostObject.GetLongPackageName();
		// Ignore reinstancing: mid-recompile the host is a REINST_*/SKEL_* class in /Engine/Transient
		// while the node path still names the real asset — legitimately different, not corruption.
		if (HostPkg == TEXT("/Engine/Transient") || NodePkg == TEXT("/Engine/Transient"))
		{
			return true;
		}
		return NodePkg.IsEmpty() || NodePkg == HostPkg;
	}

	// Realigns the library-node path's package to the authoritative host, preserving the ".Asset:SubPath"
	// tail. Returns true if a repair was applied (no-op when consistent). If OutCorruptNodePath is set,
	// the pre-repair path is returned for diagnostics.
	bool RepairInconsistentSavedPaths(FString* OutCorruptNodePath = nullptr)
	{
		if (HasConsistentSavedPaths())
		{
			return false;
		}
		const FString HostPkg = HostObject.GetLongPackageName();
		const FString NodePath = GetStoredLibraryNodePath();
		const FString NodePkg = FSoftObjectPath(NodePath).GetLongPackageName();
		if (HostPkg.IsEmpty() || NodePkg.IsEmpty() || NodePkg == HostPkg)
		{
			return false;
		}
		// Hand the caller the corrupt stored path for diagnostics before we realign it.
		if (OutCorruptNodePath)
		{
			*OutCorruptNodePath = NodePath;
		}
		SetStoredPaths(*this, HostObject, HostPkg + NodePath.RightChop(NodePkg.Len()));
		return true;
	}

	// Stored host path, unlike GetHostPath() which prefers the live entry registered for this Guid.
	const FSoftObjectPath& GetStoredHostPath() const
	{
		return HostObject;
	}

	// Stored path: LibraryNodePath if populated, else the deprecated field's string form. Const, no
	// caching; the fallback covers tagged-property loads that still carry LibraryNode_DEPRECATED.
	FString GetStoredLibraryNodePath() const
	{
		if (!LibraryNodePath.IsEmpty())
		{
			return LibraryNodePath;
		}
		if (LibraryNode_DEPRECATED.IsValid())
		{
			return LibraryNode_DEPRECATED.ToString();
		}
		return FString();
	}

	// True when either library-node-path field is set. Used by GetGuid()'s fallback to decide whether a
	// deterministic Guid can be derived (covers tagged-property loads that set only the deprecated field).
	bool HasAnyStoredLibraryNodePath() const
	{
		return !LibraryNodePath.IsEmpty() || LibraryNode_DEPRECATED.IsValid();
	}

	// Input string for the deterministic Guid ("HostObject | library-node path"). Host-qualified so
	// blueprints reusing identical local sub-paths don't collide; uses the stored (not live) path so the
	// value stays stable across the load-time bootstrap and later renames. Lowercased: object paths compare
	// case-insensitively, but NewDeterministicGuid hashes raw bytes, so case-drifted stored paths (e.g. a
	// re-cased folder) would otherwise derive divergent Guids for the same function.
	FString GetDeterministicGuidSourceString() const
	{
		return (HostObject.ToString() + TEXT("|") + GetStoredLibraryNodePath()).ToLower();
	}

	// The single place the private identity fields are written. Static so they get private access; the
	// friended owner classes above are the only callers.

	// Stamp the owned identity Guid. Accepts an invalid Guid unfiltered — non-function CollapseNodes
	// pass FGuid() and the identifier then reports IsValid() == false via GetGuid()'s fallback.
	static void SetIdentityGuid(FRigVMGraphFunctionIdentifier& Id, const FGuid& InGuid)
	{
		Id.Guid = InGuid;
	}

	// Stamp the host stored path only (UObject* routed through FSoftObjectPath). The library-node path
	// is left as-is; the caller stamps it separately via SetStoredPaths if needed.
	static void SetStoredHostPath(FRigVMGraphFunctionIdentifier& Id, const UObject* InHost)
	{
		Id.HostObject = FSoftObjectPath(InHost);
	}

	// Stamp both stored path fields together, so the identifier is never observed half-built when
	// (re)built from scratch (header build, remap, recovery).
	static void SetStoredPaths(FRigVMGraphFunctionIdentifier& Id, const FSoftObjectPath& InHostPath, const FString& InLibraryPath)
	{
		Id.HostObject = InHostPath;
		Id.LibraryNodePath = InLibraryPath;
	}

	// Rebuild a reference's stored paths from a deprecated soft-path so it recovers the same deterministic
	// Guid whether or not the referencer was loaded (shared by the load-time patch and asset-registry scan).
	// Only blueprint-backed hosts are reconstructed; other shapes stay empty to orphan cleanly, not mis-bind.
	static void PatchLegacyStoredPathsFromDeprecatedPath(FRigVMGraphFunctionIdentifier& Id, const FSoftObjectPath& InDeprecatedNodePath)
	{
		if (InDeprecatedNodePath.IsNull())
		{
			return;
		}

		FSoftObjectPath HostPath = Id.GetHostPath();
		if (HostPath.IsNull())
		{
			// Blueprint-backed host is "<asset>_C" (RigVMBlueprintGeneratedClass); other shapes stay empty.
			const FString AssetPath = InDeprecatedNodePath.GetWithoutSubPath().GetAssetPathString();
			if (!AssetPath.IsEmpty())
			{
				HostPath = FSoftObjectPath(AssetPath + TEXT("_C"));
			}
		}

		// Route through the single stored-path writer to honour the same single-writer contract.
		SetStoredPaths(Id, HostPath, InDeprecatedNodePath.ToString());
	}

protected:

	// BuildData-installed hook returning the live identifier for a Guid; unset until URigVMBuildData installs
	// it, and routed resolvers fall back to the stored fields while unset. Callers must read raw stored fields
	// off the returned copy, never the hook-routed accessors, or the hook re-enters.
	static UE_API TFunction<TOptional<FRigVMGraphFunctionIdentifier>(const FGuid&)> GetFunctionIdentifierForGuidFunc;

	static UE_API TFunction<TArray<FRigVMVariantRef>(const FGuid& InGuid)> GetVariantRefsByGuidFunc;
};

#undef UE_API
