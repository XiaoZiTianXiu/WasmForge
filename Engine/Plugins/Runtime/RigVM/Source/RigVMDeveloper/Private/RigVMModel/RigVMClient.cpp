// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMModel/RigVMClient.h"

#include "RigVMDeveloperModule.h"
#include "RigVMEditorAsset.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"
#include "Misc/TransactionObjectEvent.h"
#include "Misc/ScopedSlowTask.h"
#include "Exporters/Exporter.h"
#include "UObject/ObjectSaveContext.h"
#include "RigVMModel/RigVMControllerActions.h"
#include "RigVMModel/RigVMSchema.h"
#include "RigVMModel/Nodes/RigVMDispatchNode.h"
#include "RigVMModel/Nodes/RigVMFunctionReferenceNode.h"
#include "RigVMModel/Nodes/RigVMTemplateNode.h"
#include "RigVMCore/RigVM.h"
#include "RigVMCore/RigVMGraphFunctionHost.h"
#include "RigVMTypeUtils.h"
#include "RigVMCore/RigVMObjectArchive.h"
#include "RigVMObjectVersion.h"
#include "RigVMRuntimeAsset.h"
#include "EdGraph/RigVMEdGraph.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMClient)

#if WITH_EDITOR
#include "ScopedTransaction.h"
#endif

UObject* IRigVMClientHost::ResolveUserDefinedTypeById(const FString& InTypeName) const
{
	return nullptr;
}

bool FRigVMClient::RelocateFunctionIdentifierPaths(FRigVMGraphFunctionIdentifier& Identifier, const FString& OldHostPath, const FString& NewHostPath,
	const FString& OldFunctionLibraryPath, const FString& NewFunctionLibraryPath)
{
	const FString OldLibraryPath = OldFunctionLibraryPath + TEXT(".");
	const FString NewLibraryPath = NewFunctionLibraryPath + TEXT(".");

	// Getters return copies; remap locals and stamp both fields back together.
	const bool bWasConsistent = Identifier.HasConsistentSavedPaths();
	FString LibraryNodePath = Identifier.GetLibraryNodePathString();
	FString HostPathStr = Identifier.GetHostPath().ToString();
	bool bIdentifierChanged = false;
	if (LibraryNodePath.StartsWith(OldLibraryPath, ESearchCase::CaseSensitive))
	{
		LibraryNodePath = NewLibraryPath + LibraryNodePath.Mid(OldLibraryPath.Len());
		bIdentifierChanged = true;
	}
	// Library paths differ per host ("<Host>:RigVMFunctionLibrary" vs "<Host>:EditorData.RigVMFunctionLibrary"), so fall back to a
	// host-prefix match; the ':' guard keeps "/Pkg/A.A" from matching "/Pkg/A.ABC".
	else if (LibraryNodePath.StartsWith(OldHostPath, ESearchCase::CaseSensitive) &&
		LibraryNodePath.Len() > OldHostPath.Len() &&
		LibraryNodePath[OldHostPath.Len()] == TEXT(':'))
	{
		LibraryNodePath = NewHostPath + LibraryNodePath.Mid(OldHostPath.Len());
		bIdentifierChanged = true;
	}
	if (HostPathStr.StartsWith(OldHostPath, ESearchCase::CaseSensitive))
	{
		HostPathStr = NewHostPath + HostPathStr.Mid(OldHostPath.Len());
		bIdentifierChanged = true;
	}
	if (!bIdentifierChanged)
	{
		return false;
	}

	// A redirect keyed on a package path can satisfy one matching rule and not the other. Roll back a pair that went inconsistent;
	// a later redirect may match both fields.
	const FSoftObjectPath PreviousHostPath = Identifier.GetHostPath();
	const FString PreviousLibraryNodePath = Identifier.GetLibraryNodePathString();
	FRigVMGraphFunctionIdentifier::SetStoredPaths(Identifier, FSoftObjectPath(HostPathStr), LibraryNodePath);
	if (bWasConsistent && !Identifier.HasConsistentSavedPaths())
	{
		FRigVMGraphFunctionIdentifier::SetStoredPaths(Identifier, PreviousHostPath, PreviousLibraryNodePath);
		return false;
	}
	return true;
}

bool IRigVMClientHost::RemapFunctionIdentifiers(
	const FString& OldFunctionHostPath, const FString& NewFunctionHostPath,
	const FString& OldFunctionLibraryPath, const FString& NewFunctionLibraryPath,
	bool bNewFunctionGuids)
{
	bool bAnyChanged = false;

	// Re-GUID before the path early-out: gating it on the path comparison reintroduces source-aliasing collisions when paths are equal.
	if (bNewFunctionGuids)
	{
		if (FRigVMClient* Client = GetRigVMClient())
		{
			Client->ReassignDuplicatedFunctionGuids();
			bAnyChanged = true;
		}
	}

	if (OldFunctionHostPath.Equals(NewFunctionHostPath))
	{
		return bAnyChanged;
	}

	auto RemapIdentifier = [&OldFunctionHostPath, &NewFunctionHostPath, &OldFunctionLibraryPath, &NewFunctionLibraryPath, &bAnyChanged]
		(FRigVMGraphFunctionIdentifier& Identifier)
	{
		bAnyChanged |= FRigVMClient::RelocateFunctionIdentifierPaths(Identifier, OldFunctionHostPath, NewFunctionHostPath, OldFunctionLibraryPath, NewFunctionLibraryPath);
	};

	if (TScriptInterface<IRigVMGraphFunctionHost> FunctionHost = GetRigVMGraphFunctionHost())
	{
		if (FRigVMGraphFunctionStore* Store = FunctionHost->GetRigVMGraphFunctionStore())
		{
			for (int32 i = 0; i < 2; ++i)
			{
				TArray<FRigVMGraphFunctionData>& Functions = (i == 0) ? Store->PublicFunctions : Store->PrivateFunctions;
				for (FRigVMGraphFunctionData& Data : Functions)
				{
					RemapIdentifier(Data.Header.LibraryPointer);
					for (TPair<FRigVMGraphFunctionIdentifier, uint32>& Pair : Data.Header.Dependencies)
					{
						RemapIdentifier(Pair.Key);
					}
				}
			}
		}
	}

	if (FRigVMClient* Client = GetRigVMClient())
	{
		RigVMPathUtils::ForEachFunctionReferenceNode(Client->GetAllModels(true, true), [&RemapIdentifier](URigVMFunctionReferenceNode& FunctionReferenceNode)
		{
			RemapIdentifier(FunctionReferenceNode.ReferencedFunctionHeader.LibraryPointer);

			// Dependency keys carry stored paths too; leaving them stale keeps the duplicate referencing the source.
			for (TPair<FRigVMGraphFunctionIdentifier, uint32>& Dependency : FunctionReferenceNode.ReferencedFunctionHeader.Dependencies)
			{
				RemapIdentifier(Dependency.Key);
			}
		});
	}

	return bAnyChanged;
}

bool IRigVMClientHost::RemapUserDefinedTypePathMap(
	TMap<FString, FSoftObjectPath>& InOutMap,
	const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects)
{
	bool bChanged = false;
	for (TPair<FString, FSoftObjectPath>& Entry : InOutMap)
	{
		if (const FSoftObjectPath* NewPath = Redirects.Find(Entry.Value))
		{
			Entry.Value = *NewPath;
			bChanged = true;
		}
	}
	return bChanged;
}

bool IRigVMClientHost::OnAdvancedCopyComplete(const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects)
{
	if (Redirects.Num() == 0)
	{
		return false;
	}

	bool bAnyChanged = false;

	// 1) Function library references. One walk collects the hosts this client references, then only those are remapped:
	// RemapFunctionIdentifiers walks every model, and a copy carries tens of thousands of redirects.
	{
		TSet<FSoftObjectPath> ReferencedHostAssets;
		RigVMPathUtils::ForEachFunctionReferenceNode(GetAllModels(), [&ReferencedHostAssets](URigVMFunctionReferenceNode& ReferenceNode)
		{
			const FSoftObjectPath HostAsset = ReferenceNode.GetReferencedFunctionHeader().LibraryPointer.GetStoredHostPath().GetWithoutSubPath();
			if (!HostAsset.IsNull())
			{
				ReferencedHostAssets.Add(HostAsset);
			}
		});

		for (const FSoftObjectPath& ReferencedHost : ReferencedHostAssets)
		{
			const FSoftObjectPath* NewHost = Redirects.Find(ReferencedHost);
			if (NewHost == nullptr)
			{
				continue;
			}

			const FString OldHostPath = ReferencedHost.ToString();
			const FString NewHostPath = NewHost->ToString();
			const FString OldLibPath = OldHostPath + TEXT(":RigVMFunctionLibrary");
			const FString NewLibPath = NewHostPath + TEXT(":RigVMFunctionLibrary");

			// Path-only remap: re-GUID'ing belongs to the duplicate path.
			bAnyChanged |= RemapFunctionIdentifiers(OldHostPath, NewHostPath, OldLibPath, NewLibPath, /*bNewFunctionGuids=*/false);
		}
	}

	// 2) UDS/UDE guid->path maps on the runtime asset this host fronts (reached through the function-host interface).
	if (TScriptInterface<IRigVMGraphFunctionHost> FunctionHost = GetRigVMGraphFunctionHost())
	{
		if (UObject* HostObject = FunctionHost.GetObject())
		{
			if (HostObject->Implements<URigVMRuntimeAssetInterface>())
			{
				if (IRigVMRuntimeAssetInterface* RuntimeIface = Cast<IRigVMRuntimeAssetInterface>(HostObject))
				{
					bAnyChanged |= RemapUserDefinedTypePathMap(RuntimeIface->GetUserDefinedStructGuidToPathName(), Redirects);
					bAnyChanged |= RemapUserDefinedTypePathMap(RuntimeIface->GetUserDefinedEnumToPathName(), Redirects);
				}
			}
		}
	}

	// 3) Paths embedded in exported text (pin and trait defaults). They are plain string content no archive or property sweep
	// reaches, and a stale LibraryNodePath is worse than a dangling reference: the deterministic function-Guid bootstrap hashes it,
	// so the copy re-derives the SOURCE's function Guid on load.
	bAnyChanged |= RemapObjectPathsInExportedText(Redirects);

	return bAnyChanged;
}

bool RigVMPathUtils::ReplacePaths(FString& InOutValue, const FString& Key, const FString& NewValue)
{
	const int32 PrefixLen = NewValue.Len() - Key.Len();
	const bool bSuffixPreserving = PrefixLen > 0 && NewValue.EndsWith(Key, ESearchCase::CaseSensitive);
	return ReplacePaths(InOutValue, Key, NewValue, PrefixLen, bSuffixPreserving);
}

bool RigVMPathUtils::ReplacePaths(FString& InOutValue, const FString& Key, const FString& NewValue, int32 PrefixLen, bool bSuffixPreserving,
	bool bAnchored)
{
	const int32 KeyLen = Key.Len();
	if (!bSuffixPreserving && !bAnchored)
	{
		if (InOutValue.Contains(Key, ESearchCase::CaseSensitive))
		{
			InOutValue.ReplaceInline(*Key, *NewValue, ESearchCase::CaseSensitive);
			return true;
		}
		return false;
	}

	FString Result;
	int32 CopiedUpTo = 0;
	bool bChanged = false;
	for (int32 MatchIndex = InOutValue.Find(Key, ESearchCase::CaseSensitive);
		MatchIndex != INDEX_NONE;
		MatchIndex = InOutValue.Find(Key, ESearchCase::CaseSensitive, ESearchDir::FromStart, MatchIndex + KeyLen))
	{
		// Already remapped: this occurrence of Key is the tail of an occurrence of NewValue.
		if (bSuffixPreserving && MatchIndex >= PrefixLen && FCString::Strncmp(&InOutValue[MatchIndex - PrefixLen], *NewValue, NewValue.Len()) == 0)
		{
			continue;
		}

		// A package path continues only into its asset ('.'), a subobject (':'), or the end of a quoted/listed value; anything else
		// is a different package ("/Pkg/AB", "/Pkg/A/Sub") that has its own key when it is part of the copy.
		if (bAnchored && MatchIndex + KeyLen < InOutValue.Len())
		{
			const TCHAR Next = InOutValue[MatchIndex + KeyLen];
			if (Next != TEXT('.') && Next != TEXT(':') && Next != TEXT('\'') && Next != TEXT('"') && Next != TEXT(')') && Next != TEXT(',') && Next != TEXT(' '))
			{
				continue;
			}
		}

		Result += InOutValue.Mid(CopiedUpTo, MatchIndex - CopiedUpTo);
		Result += NewValue;
		CopiedUpTo = MatchIndex + KeyLen;
		bChanged = true;
	}

	if (bChanged)
	{
		Result += InOutValue.Mid(CopiedUpTo);
		InOutValue = MoveTemp(Result);
	}
	return bChanged;
}

void RigVMPathUtils::ForEachFunctionReferenceNode(const TArray<URigVMGraph*>& InModels, TFunctionRef<void(URigVMFunctionReferenceNode&)> InVisitor)
{
	for (URigVMGraph* Model : InModels)
	{
		if (Model == nullptr)
		{
			continue;
		}

		for (URigVMNode* Node : Model->GetNodes())
		{
			if (URigVMFunctionReferenceNode* ReferenceNode = Cast<URigVMFunctionReferenceNode>(Node))
			{
				InVisitor(*ReferenceNode);
			}
		}
	}
}

void RigVMPathUtils::BuildPathReplacements(const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects, TArray<FPathReplacement>& OutReplacements)
{
	OutReplacements.Reset();
	OutReplacements.Reserve(Redirects.Num());

	TSet<FName> SeenReplacementPackages;
	auto AddReplacement = [&OutReplacements](FString&& InKey, FString&& InValue, bool bAnchored)
	{
		FPathReplacement& Replacement = OutReplacements.AddDefaulted_GetRef();
		Replacement.Key = MoveTemp(InKey);
		Replacement.Value = MoveTemp(InValue);
		Replacement.PrefixLen = Replacement.Value.Len() - Replacement.Key.Len();
		Replacement.bSuffixPreserving = Replacement.PrefixLen > 0 && Replacement.Value.EndsWith(Replacement.Key, ESearchCase::CaseSensitive);
		Replacement.bAnchored = bAnchored;
	};

	for (const TPair<FSoftObjectPath, FSoftObjectPath>& Redirect : Redirects)
	{
		// Subobject rows add nothing (rewriting the asset prefix covers them), and there are >150k of them for a few thousand packages.
		if (Redirect.Key.IsNull() || Redirect.Value.IsNull() || !Redirect.Key.GetSubPathString().IsEmpty())
		{
			continue;
		}

		AddReplacement(Redirect.Key.ToString(), Redirect.Value.ToString(), /*bAnchored=*/false);

		// Package-only strings ("/Game/A" with no ".Asset") match neither asset-level key.
		bool bAlreadySeen = false;
		SeenReplacementPackages.Add(Redirect.Key.GetLongPackageFName(), &bAlreadySeen);
		if (!bAlreadySeen)
		{
			AddReplacement(Redirect.Key.GetLongPackageName(), Redirect.Value.GetLongPackageName(), /*bAnchored=*/true);
		}
	}

	// Longest first so a path that is a prefix of another cannot rewrite it out from under the longer match.
	OutReplacements.Sort([](const FPathReplacement& A, const FPathReplacement& B)
	{
		return A.Key.Len() > B.Key.Len();
	});
}

bool RigVMPathUtils::ApplyPathReplacements(const FString& InValue, const TArray<FPathReplacement>& InReplacements, const TArray<FString>& InSourceRoots, FString& OutValue)
{
	if (InValue.IsEmpty())
	{
		return false;
	}

	// Cheap reject first: almost no value contains a relocated path, and a few substring tests against the source roots prove it.
	bool bMayContainSourcePath = false;
	for (const FString& SourceRoot : InSourceRoots)
	{
		if (InValue.Contains(SourceRoot, ESearchCase::CaseSensitive))
		{
			bMayContainSourcePath = true;
			break;
		}
	}
	if (!bMayContainSourcePath)
	{
		return false;
	}

	OutValue = InValue;
	for (const FPathReplacement& Replacement : InReplacements)
	{
		ReplacePaths(OutValue, Replacement.Key, Replacement.Value, Replacement.PrefixLen, Replacement.bSuffixPreserving, Replacement.bAnchored);
	}
	return OutValue != InValue;
}

bool IRigVMClientHost::RemapObjectPathsInExportedText(const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects)
{
	FRigVMClient* Client = GetRigVMClient();
	if (Client == nullptr)
	{
		return false;
	}

	// Hot path: per pin default across every copied host (45 of 52 minutes of a 3k-package copy before BuildPathReplacements).
	TArray<RigVMPathUtils::FPathReplacement> Replacements;
	RigVMPathUtils::BuildPathReplacements(Redirects, Replacements);
	if (Replacements.IsEmpty())
	{
		return false;
	}

	// A pin default with no '/' (numbers, bools, bare names - the vast majority) cannot hold a path.
	static const TArray<FString> SlashOnly = { TEXT("/") };
	auto ApplyReplacements = [&Replacements](const FString& InValue, FString& OutValue) -> bool
	{
		return RigVMPathUtils::ApplyPathReplacements(InValue, Replacements, SlashOnly, OutValue);
	};

	// Rewrite at the outermost pin carrying the path: a struct pin holds the whole exported value, sub-pins only slices of it.
	TFunction<int32(URigVMController*, URigVMPin*)> RemapPin = [&ApplyReplacements, &RemapPin](URigVMController* InController, URigVMPin* InPin) -> int32
	{
		if (InPin->IsExecuteContext())
		{
			return 0;
		}

		FString NewDefaultValue;
		if (ApplyReplacements(InPin->GetDefaultValue(), NewDefaultValue))
		{
			InController->SetPinDefaultValue(InPin, NewDefaultValue, true, false, false, true);
			return 1;
		}

		int32 NumRewritten = 0;
		for (URigVMPin* SubPin : InPin->GetSubPins())
		{
			NumRewritten += RemapPin(InController, SubPin);
		}
		return NumRewritten;
	};

	int32 NumRewritten = 0;
	for (URigVMGraph* Graph : Client->GetAllModels(true, true))
	{
		if (Graph == nullptr)
		{
			continue;
		}

		URigVMController* Controller = Client->GetOrCreateController(Graph);
		if (Controller == nullptr)
		{
			continue;
		}

		// A data repair, not a user edit: notifications would recompile once per pin while the asset is only partly corrected.
		FRigVMControllerNotifGuard NotifGuard(Controller);
		for (URigVMNode* Node : Graph->GetNodes())
		{
			for (URigVMPin* Pin : Node->GetPins())
			{
				NumRewritten += RemapPin(Controller, Pin);
			}
		}
	}

	// A trait root pin keeps its default in a property bag as well. SetPinDefaultValue on the root pin distributes the value to the
	// sub-pins and writes the bag only when a member has no sub-pin, so the bag's tracked soft paths would still import the source.
	NumRewritten += Client->RemapTraitDefaultValues([&ApplyReplacements](const UScriptStruct*, const FString& InValue, FString& OutValue)
	{
		return ApplyReplacements(InValue, OutValue);
	});

	return NumRewritten > 0;
}

TScriptInterface<IRigVMGraphFunctionHost> FRigVMClient::GetRigVMGraphFunctionHost() const
{
	// Resolve under the lock, call outside it: the host getter may re-enter the client (lazy patching).
	IRigVMClientHost* ClientHost = nullptr;
	{
		UE::TScopeLock Lock(OuterClientHostLock);
		ClientHost = Cast<IRigVMClientHost>(OuterClientHost.Get());
	}
	return ClientHost ? ClientHost->GetRigVMGraphFunctionHost() : TScriptInterface<IRigVMGraphFunctionHost>();
}

void FRigVMClient::CaptureDuplicateSourceLibraryPath()
{
	// Last moment the source path is reachable: PostDuplicateSuper recreates a Blueprint host's store empty.
	// Guarded like HandlePostDuplicate, since the store read below triggers a lazy host's load repair.
	TGuardValue<bool> RemapGuard(bIsRemappingFunctionIdentifiers, true);
	TGuardValue<bool> NotificationsGuard(bSuspendNotifications, true);

	IRigVMClientHost* Host = Cast<IRigVMClientHost>(GetOuter());
	if (!Host)
	{
		return;
	}

	TScriptInterface<IRigVMGraphFunctionHost> FunctionHost = Host->GetRigVMGraphFunctionHost();
	if (!FunctionHost)
	{
		return;
	}

	const FRigVMGraphFunctionStore* Store = FunctionHost->GetRigVMGraphFunctionStore();
	if (Store == nullptr)
	{
		return;
	}

	// Stored node paths are plain FStrings that duplication never fixes up, so they still name the source.
	const FString PostDuplicateLibraryPrefix = FSoftObjectPath(GetFunctionLibrary()).ToString() + TEXT(".");

	for (int32 StoreIndex = 0; StoreIndex < 2; ++StoreIndex)
	{
		const TArray<FRigVMGraphFunctionData>& Functions = (StoreIndex == 0) ? Store->PublicFunctions : Store->PrivateFunctions;
		for (const FRigVMGraphFunctionData& Data : Functions)
		{
			// Stored string, not GetLibraryNodePathString: the copy aliases the source's Guid until
			// ReassignDuplicatedFunctionGuids runs, so the resolving accessor can answer from the source.
			const FString StoredNodePath = Data.Header.LibraryPointer.GetStoredLibraryNodePath();
			// An entry already naming this copy's library would capture old == new.
			if (StoredNodePath.IsEmpty() || StoredNodePath.StartsWith(PostDuplicateLibraryPrefix))
			{
				continue;
			}
			int32 LastDotIndex = INDEX_NONE;
			if (StoredNodePath.FindLastChar(TEXT('.'), LastDotIndex))
			{
				DuplicateSourceLibraryPath = FSoftObjectPath(StoredNodePath.Left(LastDotIndex));
				return;
			}
		}
	}
}

// Process-wide: an advanced copy duplicates assets one at a time, so a reference can target a function duplicated later;
// an end-of-copy pass consumes the accumulated remaps. The copy's customization resets them at its start and end; a plain
// duplicate outside a copy reads only its client's LastDuplicate maps.
static TMap<FGuid, FGuid> GAccumulatedDuplicateFunctionGuidRemap;

// The header each new Guid belongs to, recorded at re-GUID time; searching for it later can land on the source's store.
static TMap<FGuid, FRigVMGraphFunctionHeader> GAccumulatedDuplicateFunctionHeaders;

const TMap<FGuid, FGuid>& FRigVMClient::GetAccumulatedDuplicateFunctionGuidRemap()
{
	return GAccumulatedDuplicateFunctionGuidRemap;
}

void FRigVMClient::ResetAccumulatedDuplicateFunctionGuidRemap()
{
	GAccumulatedDuplicateFunctionGuidRemap.Reset();
	GAccumulatedDuplicateFunctionHeaders.Reset();
}

const TMap<FGuid, FRigVMGraphFunctionHeader>& FRigVMClient::GetAccumulatedDuplicateFunctionHeaders()
{
	return GAccumulatedDuplicateFunctionHeaders;
}

void FRigVMClient::HandlePostDuplicate(bool bDuplicateForPIE)
{
	// Consume the capture up front so the early-outs below don't leave it stale on the copy.
	FString OldFunctionHostPath;
	FString OldFunctionLibraryPath = DuplicateSourceLibraryPath.ToString();
	DuplicateSourceLibraryPath.Reset();

	// PIE copies must keep their identities.
	if (bDuplicateForPIE)
	{
		return;
	}

	IRigVMClientHost* Host = Cast<IRigVMClientHost>(GetOuter());
	if (!Host)
	{
		return;
	}

	bool bRemappedPaths = false;
	{
		// The guard defers any load repair triggered mid-remap (lazy-patching hosts touch the store here);
		// suspended notifications keep graph-modified handlers from compiling half-remapped data.
		TGuardValue<bool> RemapGuard(bIsRemappingFunctionIdentifiers, true);
		TGuardValue<bool> NotificationsGuard(bSuspendNotifications, true);

		// Hosts need the mapping to re-aim function Guids stored outside the RigVM model (UAF bindings).
		LastDuplicateFunctionGuidRemap.Reset();
		LastDuplicateArgumentGuidRemap.Reset();
		ReassignDuplicatedFunctionGuids(&LastDuplicateFunctionGuidRemap, &LastDuplicateArgumentGuidRemap);
		GAccumulatedDuplicateFunctionGuidRemap.Append(LastDuplicateFunctionGuidRemap);

		const FString NewFunctionHostPath = FSoftObjectPath(GetRigVMGraphFunctionHost().GetObject()).ToString();
		const FString NewFunctionLibraryPath = FSoftObjectPath(GetFunctionLibrary()).ToString();

		// Fallback when the capture found nothing: duplication fixes up HostObject soft paths but not the
		// FString node paths, so those still name the source. Guarding here also spares a lazy host an
		// early load repair.
		if (OldFunctionLibraryPath.IsEmpty())
		{
			if (TScriptInterface<IRigVMGraphFunctionHost> FunctionHost = Host->GetRigVMGraphFunctionHost())
			{
				if (const FRigVMGraphFunctionStore* Store = FunctionHost->GetRigVMGraphFunctionStore())
				{
					const FString NewLibraryPrefix = NewFunctionLibraryPath + TEXT(".");
					for (int32 StoreIndex = 0; StoreIndex < 2; ++StoreIndex)
					{
						const TArray<FRigVMGraphFunctionData>& Functions = (StoreIndex == 0) ? Store->PublicFunctions : Store->PrivateFunctions;
						for (const FRigVMGraphFunctionData& Data : Functions)
						{
							const FString StoredNodePath = Data.Header.LibraryPointer.GetStoredLibraryNodePath();
							if (StoredNodePath.IsEmpty() || StoredNodePath.StartsWith(NewLibraryPrefix))
							{
								continue;
							}
							// A candidate with no '.' is malformed; keep scanning rather than abandon the array.
							int32 LastDotIndex = INDEX_NONE;
							if (StoredNodePath.FindLastChar(TEXT('.'), LastDotIndex))
							{
								OldFunctionLibraryPath = StoredNodePath.Left(LastDotIndex);
								break;
							}
						}
						// Public functions win; without this the private scan would overwrite their result.
						if (!OldFunctionLibraryPath.IsEmpty())
						{
							break;
						}
					}
				}
			}
		}

		// Old host path by asset-path substitution: the host may live beside the library rather than on
		// its outer chain (a blueprint's host is the generated class), so swap the asset path both
		// library paths carry ahead of their subobject part.
		if (!OldFunctionLibraryPath.IsEmpty())
		{
			const FString OldAssetPath = FSoftObjectPath(OldFunctionLibraryPath).GetAssetPath().ToString();
			const FString NewAssetPath = FSoftObjectPath(NewFunctionLibraryPath).GetAssetPath().ToString();
			if (!OldAssetPath.IsEmpty() && !NewAssetPath.IsEmpty())
			{
				OldFunctionHostPath = NewFunctionHostPath.Replace(*NewAssetPath, *OldAssetPath);
				// old == new makes RemapFunctionIdentifiers early-out, stranding the copy on source paths.
				ensureMsgf(OldAssetPath == NewAssetPath || OldFunctionHostPath != NewFunctionHostPath,
					TEXT("Could not derive the source function host for asset '%s' -> '%s' (host '%s')"),
					*OldAssetPath, *NewAssetPath, *NewFunctionHostPath);
			}
		}

		// Both prefixes required: an empty old prefix would match every stored path.
		if (!OldFunctionHostPath.IsEmpty() && !OldFunctionLibraryPath.IsEmpty())
		{
			Host->RemapFunctionIdentifiers(OldFunctionHostPath, NewFunctionHostPath, OldFunctionLibraryPath, NewFunctionLibraryPath, /*bNewFunctionGuids=*/false);
			bRemappedPaths = true;
		}
	}

	// Register the copy's public functions under their fresh identities: nothing else does until the first
	// save re-registers them from asset tags. bRemappedPaths only proves the remap was attempted.
	if (bRemappedPaths)
	{
		if (TScriptInterface<IRigVMGraphFunctionHost> FunctionHost = Host->GetRigVMGraphFunctionHost())
		{
			if (const FRigVMGraphFunctionStore* Store = FunctionHost->GetRigVMGraphFunctionStore())
			{
				const FString LiveHostPath = FSoftObjectPath(GetRigVMGraphFunctionHost().GetObject()).ToString();
				const FString LiveLibraryPrefix = FSoftObjectPath(GetFunctionLibrary()).ToString() + TEXT(".");
				URigVMBuildData* BuildData = URigVMBuildData::Get();
				for (const FRigVMGraphFunctionData& Data : Store->PublicFunctions)
				{
					// Stored paths, not the resolving getters: those prefer the live entry for the Guid, which
					// is exactly what is not registered yet. Host and node path remap independently.
					const FRigVMGraphFunctionIdentifier& Identifier = Data.Header.LibraryPointer;
					if (Identifier.GetStoredHostPath().ToString() != LiveHostPath ||
						!Identifier.GetStoredLibraryNodePath().StartsWith(LiveLibraryPrefix))
					{
						continue;
					}
					BuildData->RegisterPublicFunction(Identifier, Data.Header);
				}

				// Publish the finished headers (private functions included) after the identifier remap, so they name the copy.
				for (int32 StoreIndex = 0; StoreIndex < 2; ++StoreIndex)
				{
					const TArray<FRigVMGraphFunctionData>& Functions = (StoreIndex == 0) ? Store->PublicFunctions : Store->PrivateFunctions;
					for (const FRigVMGraphFunctionData& Data : Functions)
					{
						const FGuid FunctionGuid = Data.Header.LibraryPointer.GetGuid();
						if (FunctionGuid.IsValid())
						{
							GAccumulatedDuplicateFunctionHeaders.Add(FunctionGuid, Data.Header);
						}
					}
				}
			}
		}

		// Second chance for reference nodes the re-GUID pass could not re-aim: a Guid that predates the copy is in no map, and the
		// stored paths still named the source then. Now that the paths are right, the name fallback can do its job.
		if (URigVMFunctionLibrary* Library = GetFunctionLibrary())
		{
			const FString LiveHostPath = FSoftObjectPath(GetRigVMGraphFunctionHost().GetObject()).ToString();
			if (!LiveHostPath.IsEmpty())
			{
				// Membership, not resolvability: while the copy runs the source is still loaded, so a node holding the source's Guid resolves
				// fine. What gives it away is a node claiming our host path while naming a Guid our library does not have.
				TSet<FGuid> LocalFunctionGuids;
				for (const URigVMLibraryNode* LibraryNode : Library->GetFunctions())
				{
					if (LibraryNode != nullptr)
					{
						LocalFunctionGuids.Add(LibraryNode->GetFunctionIdentifier().GetGuid());
					}
				}

				int32 NumRepaired = 0;
				for (URigVMGraph* Graph : GetAllModels(true, true))
				{
					if (Graph == nullptr)
					{
						continue;
					}
					for (URigVMNode* Node : Graph->GetNodes())
					{
						URigVMFunctionReferenceNode* ReferenceNode = Cast<URigVMFunctionReferenceNode>(Node);
						if (ReferenceNode == nullptr)
						{
							continue;
						}

						const FRigVMGraphFunctionHeader& RefHeader = ReferenceNode->GetReferencedFunctionHeader();

						// The stored path: the resolving getter answers from BuildData, which still knows the source's Guid and would
						// name the source host for exactly the nodes this pass exists to repair.
						if (!RefHeader.LibraryPointer.GetStoredHostPath().ToString().Equals(LiveHostPath, ESearchCase::IgnoreCase))
						{
							// Points at another asset - not ours to re-aim by name.
							continue;
						}
						if (LocalFunctionGuids.Contains(RefHeader.LibraryPointer.GetGuid()))
						{
							continue;
						}

						if (URigVMCollapseNode* LocalFunction = Cast<URigVMCollapseNode>(Library->FindFunction(RefHeader.Name)))
						{
							ReferenceNode->RewriteReferencedFunctionGuid(LocalFunction->GetFunctionGuid(), LastDuplicateArgumentGuidRemap);
							++NumRepaired;
						}
					}
				}

				UE_LOGF(LogRigVMDeveloper, Verbose,
					"HandlePostDuplicate: re-aimed %d function reference node(s) that named a foreign function Guid.", NumRepaired);
			}
		}
	}
}

void FRigVMClient::HandlePostRename(const FString& OldAssetPath, const FString& NewAssetPath, const FString& OldName, const FString& NewName)
{
	IRigVMClientHost* Host = Cast<IRigVMClientHost>(GetOuter());
	if (!Host || OldAssetPath == NewAssetPath)
	{
		return;
	}

	{
		TGuardValue<bool> RemapGuard(bIsRemappingFunctionIdentifiers, true);

		// Derive the old paths from the live ones: the asset moved New -> Old, and the library subpath carries the object name.
		const FString NewFunctionHostPath = FSoftObjectPath(GetRigVMGraphFunctionHost().GetObject()).ToString();
		const FString NewFunctionLibraryPath = FSoftObjectPath(GetFunctionLibrary()).ToString();
		const FString OldFunctionHostPath = NewFunctionHostPath.Replace(*NewAssetPath, *OldAssetPath);
		const FString OldFunctionLibraryPath = NewFunctionLibraryPath
			.Replace(*NewAssetPath, *OldAssetPath)
			.Replace(*NewName, *OldName);

		// Rename/move: remap stored paths only; re-GUID'ing would corrupt a rename.
		Host->RemapFunctionIdentifiers(OldFunctionHostPath, NewFunctionHostPath, OldFunctionLibraryPath, NewFunctionLibraryPath, /*bNewFunctionGuids=*/false);
	}

	// The remap only rewrites this asset's own store and graphs. Re-point loaded references in other
	// assets (their stored host paths dangle post-rename, so the Guid-keyed push adopts them) and
	// refresh the BuildData entries; unloaded references self-heal against the host's store on load.
	if (TScriptInterface<IRigVMGraphFunctionHost> FunctionHost = Host->GetRigVMGraphFunctionHost())
	{
		if (FRigVMGraphFunctionStore* Store = FunctionHost->GetRigVMGraphFunctionStore())
		{
			URigVMBuildData* BuildData = URigVMBuildData::Get();
			for (int32 i = 0; i < 2; ++i)
			{
				const TArray<FRigVMGraphFunctionData>& Functions = (i == 0) ? Store->PublicFunctions : Store->PrivateFunctions;
				for (const FRigVMGraphFunctionData& Data : Functions)
				{
					if (i == 0)
					{
						// Re-home the registration: drop the entry made under the old source, then register
						// the same Guid under the renamed one (a plain register would refuse the new source).
						BuildData->UnregisterPublicFunction(Data.Header.LibraryPointer);
						BuildData->RegisterPublicFunction(Data.Header.LibraryPointer, Data.Header);
					}
					UpdateFunctionReferences(Data.Header, false, false);
				}
			}
		}
	}
}

void FRigVMClient::ReassignDuplicatedFunctionGuids(TMap<FGuid, FGuid>* OutFunctionGuidOldToNew, TMap<FGuid, FGuid>* OutArgumentGuidOldToNew)
{
#if WITH_EDITOR
	// A duplicated asset must hold its OWN function identities, not Guid-aliases of the source's. Two passes
	// below: re-GUID every definition, then re-aim this duplicate's internal references at the new identities.

	URigVMFunctionLibrary* Library = GetFunctionLibrary();
	if (!Library)
	{
		return;
	}

	// Pass 1: re-GUID every function definition. The maps let Pass 2 recognise and rewrite internal references.
	TMap<FGuid, FGuid> FunctionGuidOldToNew;
	TMap<FGuid, FGuid> ArgumentGuidOldToNew;

	// Kept apart so Pass 2's identity lookups stay unambiguous; merged into the caller's map at the end.
	TMap<FGuid, FGuid> OldVariantGuidToNewFunctionGuid;
	const TArray<URigVMLibraryNode*> Functions = Library->GetFunctions();
	for (URigVMLibraryNode* LibraryNode : Functions)
	{
		URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(LibraryNode);
		if (!CollapseNode)
		{
			continue;
		}
		// Skip a node with no valid old Guid - nothing a reference could have pointed at.
		if (!CollapseNode->GetFunctionGuid().IsValid())
		{
			continue;
		}
		CollapseNode->ReGuidAsDuplicatedFunction(FunctionGuidOldToNew, ArgumentGuidOldToNew);

		// Mint a fresh variant Guid (a plain duplicate isn't in the source's variant family). Write BOTH the
		// library's FunctionToVariant and the store's Header.Variant in lock-step so it survives save/reload.
		const FGuid NewVariantGuid = FRigVMVariant::GenerateGUID();
		if (FRigVMVariant* Variant = Library->GetFunctionVariant(CollapseNode->GetFName()))
		{
			// References authored before FromHeader switched to the identity Guid store the variant Guid; record it before it is replaced.
			if (Variant->Guid.IsValid() && Variant->Guid != NewVariantGuid)
			{
				OldVariantGuidToNewFunctionGuid.Add(Variant->Guid, CollapseNode->GetFunctionGuid());
			}
			Variant->Guid = NewVariantGuid;
		}
		if (FRigVMGraphFunctionStore* Store = FindFunctionStore(CollapseNode))
		{
			if (FRigVMGraphFunctionData* Data = Store->FindFunctionByName(CollapseNode->GetFName()))
			{
				Data->Header.Variant.Guid = NewVariantGuid;

				// Stamp the new identity into the store header too, else a copied store keeps the source's Guid.
				FRigVMGraphFunctionIdentifier::SetIdentityGuid(Data->Header.LibraryPointer, CollapseNode->GetFunctionGuid());

				// Publish the finished header so consumers can re-aim references without a store search.
				GAccumulatedDuplicateFunctionHeaders.Add(CollapseNode->GetFunctionGuid(), Data->Header);
			}
		}
	}

	// No functions re-GUID'd: no internal references to rewrite (the caller's map stays empty too).
	if (FunctionGuidOldToNew.IsEmpty())
	{
		return;
	}

	// Pass 2: rewrite the duplicate's INTERNAL function references to the new identities.
	int32 RewrittenReferenceCount = 0;
	const FString LiveHostPath = FSoftObjectPath(GetRigVMGraphFunctionHost().GetObject()).ToString();
	const TArray<URigVMGraph*> AllModels = GetAllModels(true, true);
	for (URigVMGraph* Graph : AllModels)
	{
		if (!Graph)
		{
			continue;
		}
		for (URigVMNode* Node : Graph->GetNodes())
		{
			URigVMFunctionReferenceNode* ReferenceNode = Cast<URigVMFunctionReferenceNode>(Node);
			if (!ReferenceNode)
			{
				continue;
			}
			// In the Pass-1 map: internal reference, re-aim it; otherwise fall through to the name match.
			const FRigVMGraphFunctionHeader& RefHeader = ReferenceNode->GetReferencedFunctionHeader();
			const FGuid TargetFunctionGuid = RefHeader.LibraryPointer.GetGuid();
			if (const FGuid* NewFunctionGuid = FunctionGuidOldToNew.Find(TargetFunctionGuid))
			{
				ReferenceNode->RewriteReferencedFunctionGuid(*NewFunctionGuid, ArgumentGuidOldToNew);
				++RewrittenReferenceCount;
				continue;
			}
			// Legacy/mixed identity: a self-hosted reference whose Guid predates the refactor (or was derived
			// from partially fixed-up paths) cannot match the map. Resolve by name against the local library.
			if (!LiveHostPath.IsEmpty() && RefHeader.LibraryPointer.GetHostPath().ToString().Equals(LiveHostPath, ESearchCase::IgnoreCase))
			{
				if (URigVMCollapseNode* LocalFunction = Cast<URigVMCollapseNode>(Library->FindFunction(RefHeader.Name)))
				{
					ReferenceNode->RewriteReferencedFunctionGuid(LocalFunction->GetFunctionGuid(), ArgumentGuidOldToNew);
					++RewrittenReferenceCount;
					continue;
				}
			}
		}
	}

	UE_LOGF(LogRigVMDeveloper, Verbose,
		"ReassignDuplicatedFunctionGuids: re-GUID'd %d function(s) and rewrote %d internal reference(s).",
		FunctionGuidOldToNew.Num(), RewrittenReferenceCount);

	if (OutFunctionGuidOldToNew != nullptr)
	{
		OutFunctionGuidOldToNew->Append(FunctionGuidOldToNew);
		OutFunctionGuidOldToNew->Append(OldVariantGuidToNewFunctionGuid);
	}
	if (OutArgumentGuidOldToNew != nullptr)
	{
		OutArgumentGuidOldToNew->Append(ArgumentGuidOldToNew);
	}
#endif
}

void FRigVMClient::SetDefaultSchemaClass(TSubclassOf<URigVMSchema> InSchemaClass)
{
	check(InSchemaClass);

	if(InSchemaClass == DefaultSchemaClass)
	{
		return;
	}

	DefaultSchemaClass = InSchemaClass;

	UE::TScopeLock Lock(ControllersLock);
	for(TPair<FSoftObjectPath, TObjectPtr<URigVMController>>& ObjectControllerPair : Controllers)
	{
		ObjectControllerPair.Value->SetSchemaClass(InSchemaClass);
	}
}

void FRigVMClient::SetControllerClass(TSubclassOf<URigVMController> InControllerClass)
{
	check(InControllerClass);

	if (InControllerClass == ControllerClass)
	{
		return;
	}

	for (URigVMGraph* Model : GetModels())
	{
		RemoveController(Model);
	}

	ControllerClass = InControllerClass;
}

void FRigVMClient::SetOuterClientHost(UObject* InOuterClientHost, const FName& InOuterClientHostPropertyName)
{
	{
		UE::TScopeLock Lock(OuterClientHostLock);
	
		OuterClientHost = InOuterClientHost;
		OuterClientPropertyName = InOuterClientHostPropertyName;
	
		check(OuterClientHost->Implements<URigVMClientHost>());
		check(GetOuterClientProperty() != nullptr);
	}

	// create the null graph / default controller.
	// we need this to react to notifs without a valid graph
	// such as interaction brackets.
	static const URigVMGraph* NullGraph = nullptr;
	GetOrCreateController(NullGraph);
}

void FRigVMClient::SetFromDeprecatedData(URigVMGraph* InDefaultGraph, URigVMFunctionLibrary* InFunctionLibrary)
{
	if(GetDefaultModel() != InDefaultGraph ||
		GetFunctionLibrary() != InFunctionLibrary)
	{
		if(GetDefaultModel() == InDefaultGraph)
		{
			Models.Reset();
		}
		
		if(InFunctionLibrary == nullptr)
		{
			Swap(FunctionLibrary, InFunctionLibrary);
		}

		Reset();
		if(InDefaultGraph)
		{
			AddModel(InDefaultGraph, false);
		}
		if(InFunctionLibrary)
		{
			AddModel(InFunctionLibrary, false);
		}
	}
}

void FRigVMClient::SetExternalModelHost(IRigVMClientExternalModelHost* InExternalModelHost)
{
	// We dont allow this to be set dynamically, assume it is set once at creation time
	check(ExternalModelHost == nullptr);

	ExternalModelHost = InExternalModelHost;
}

FRigVMClient& FRigVMClient::operator=(const FRigVMClient& InOther)
{
	OnGetFocusedGraphDelegate = InOther.OnGetFocusedGraphDelegate;
	DefaultSchemaClass = InOther.DefaultSchemaClass;
	ControllerClass = InOther.ControllerClass;
	Models = InOther.Models;
	FunctionLibrary = InOther.FunctionLibrary;

	{
		UE::TScopeLock Lock(ControllersLock);
		Controllers = InOther.Controllers;
	}
	ActionStack = InOther.ActionStack;

	UndoRedoIndex = 0;
	UndoStack.Reset();
	RedoStack.Reset();

	bSuspendNotifications = InOther.bSuspendNotifications;
	bIgnoreModelNotifications = InOther.bIgnoreModelNotifications;
	bDefaultModelCanBeRemoved = InOther.bDefaultModelCanBeRemoved;
	bSuspendModelNotificationsForOthers = InOther.bSuspendModelNotificationsForOthers;

	{
		UE::TScopeLock Lock(OuterClientHostLock);
		OuterClientHost = InOther.OuterClientHost;
		OuterClientPropertyName = InOther.OuterClientPropertyName;
	}
	ExternalModelHost = InOther.ExternalModelHost;

#if WITH_EDITOR
	PostGraphModifiedDelegate = InOther.PostGraphModifiedDelegate;
#endif // WITH_EDITOR
	
	return *this;
}

void FRigVMClient::Reset()
{
	for(URigVMGraph* Model : GetModels())
	{
		DestroyObject(Model);
	}

	{
		UE::TScopeLock Lock(ControllersLock);
		for(auto Pair : Controllers)
		{
			DestroyObject(Pair.Value);
		}
		Controllers.Reset();
	}
	
	DestroyObject(FunctionLibrary);

	Models.Reset();
	FunctionLibrary = nullptr;

	ResetActionStack();
}

URigVMSchema* FRigVMClient::GetDefaultSchema() const
{
	check(DefaultSchemaClass);
	return DefaultSchemaClass->GetDefaultObject<URigVMSchema>();
}

URigVMGraph* FRigVMClient::GetDefaultModel() const
{
	if(GetModels().IsEmpty())
	{
		return nullptr;
	}
	return GetModel(0);
}

URigVMGraph* FRigVMClient::GetModel(int32 InIndex) const
{
	const TArray<TObjectPtr<URigVMGraph>>& LocalModels = GetModels();
	if(LocalModels.IsValidIndex(InIndex))
	{
		return LocalModels[InIndex];
	}
	return nullptr;
}


URigVMGraph* FRigVMClient::GetModel(const UEdGraph* InEdGraph) const
{
	if (InEdGraph == nullptr)
	{
		return GetDefaultModel();
	}

//#if WITH_EDITORONLY_DATA
//	if (InEdGraph == FunctionLibraryEdGraph)
//	{
//		return RigVMClient.GetFunctionLibrary();
//	}
//#endif

	const URigVMEdGraph* RigGraph = Cast< URigVMEdGraph>(InEdGraph);
	check(RigGraph);
	return GetModel(RigGraph->ModelNodePath);

}

URigVMGraph* FRigVMClient::GetModel(const FString& InNodePathOrName) const
{
	if(InNodePathOrName.IsEmpty())
	{
		return GetDefaultModel();
	}

	TArray<URigVMGraph*> ModelsAndFunctionLibrary = GetAllModels(true, false);
	for(URigVMGraph* Model : ModelsAndFunctionLibrary)
	{
		if(Model->GetNodePath() == InNodePathOrName || Model->GetName() == InNodePathOrName)
		{
			return Model;
		}

		static constexpr TCHAR NodePathPrefixFormat[] = TEXT("%s|");
		const FString NodePathPrefix = FString::Printf(NodePathPrefixFormat, *Model->GetNodePath());
		if(InNodePathOrName.StartsWith(NodePathPrefix))
		{
			const FString RemainingNodePath = InNodePathOrName.Mid(NodePathPrefix.Len());
			if(const URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(Model->FindNode(RemainingNodePath)))
			{
				return CollapseNode->GetContainedGraph();
			}
		}
	}
	return nullptr;
}

URigVMGraph* FRigVMClient::GetModel(const UObject* InEditorSideObject) const
{
	check(InEditorSideObject);

	if (InEditorSideObject->Implements<URigVMEditorSideObject>())
	{
		const IRigVMEditorSideObject* UserInterfaceGraph = Cast<IRigVMEditorSideObject>(InEditorSideObject);
		return GetModel(UserInterfaceGraph->GetRigVMNodePath());
	}

	return nullptr;
}

void FRigVMClient::RefreshAllModels(ERigVMLoadType InLoadType, bool bEnablePostLoadHashing, bool& bIsCompiling)
{
	const bool bIsPostLoad = InLoadType == ERigVMLoadType::PostLoad;

	// avoid any compute if the current structure hashes match with the serialized ones
	if (bEnablePostLoadHashing && GetStructureHash() == GetSerializedStructureHash())
	{
		if (bIsPostLoad)
		{
			TArray<URigVMGraph*> ModelGraphs = GetAllModels(true, true);
			Algo::Reverse(ModelGraphs);
			for (URigVMGraph* ModelGraph : ModelGraphs)
			{
				URigVMController* Controller = GetOrCreateController(ModelGraph);
				URigVMController::FRestoreLinkedPathSettings Settings;
				Settings.bFollowCoreRedirectors = true;
				Settings.bRelayToOrphanPins = true;
				Controller->ProcessDetachedLinks(Settings);
			}
		}
		return;
	}

	TGuardValue<bool> IsCompilingGuard(bIsCompiling, true);
	TGuardValue<bool> ClientIgnoreModificationsGuard(bIgnoreModelNotifications, true);

	TArray<URigVMGraph*> AllModelsLeavesFirst = GetAllModelsLeavesFirst(true);
	TMap<const URigVMGraph*, TArray<URigVMController::FLinkedPath>> LinkedPaths;

	// Per-graph old->new remap for reference argument pins renamed while a referencing graph was unloaded:
	// the second-pass RestoreLinkedPaths has no per-node remap and would otherwise drop links under the old name.
	TMap<const URigVMGraph*, TMap<FString, FString>> RenamedReferencePinPaths;

	if (ensure(IsInGameThread()))
	{
		TArray<URigVMController::FRepopulatePinsNodeData> RepopulatePinsNodesData;
		constexpr int32 REPOPULATE_NODES_NUM_RESERVED = 800;
		RepopulatePinsNodesData.Reserve(REPOPULATE_NODES_NUM_RESERVED);

		for (URigVMGraph* Graph : AllModelsLeavesFirst)
		{
			URigVMController* Controller = GetOrCreateController(Graph);
			// temporarily disable default value validation during load time, serialized values should always be accepted
			TGuardValue<bool> PerGraphDisablePinDefaultValueValidation(Controller->bValidatePinDefaults, false);
			TGuardValue<bool> GuardEditGraph(Graph->bEditable, true);
			FRigVMControllerNotifGuard NotifGuard(Controller, true);
			
			// Capture links by pin path BEFORE repopulating, while renamed pins still carry their OLD paths;
			// RepopulatePins renames the live pins (by stable argument Guid) and the restore remaps old->new.
			LinkedPaths.Add(Graph, Controller->GetLinkedPaths());

			const TArray<URigVMNode*> Nodes = Graph->GetNodes();
			if (Nodes.Num() > 0)
			{
				RepopulatePinsNodesData.Reset();

				for (URigVMNode* Node : Nodes)
				{
					Controller->GenerateRepopulatePinsNodeData(RepopulatePinsNodesData, Node, true, true);
				}

#if UE_RIGVMCONTROLLER_VERBOSE_REPOPULATE
				UE_LOGF(LogRigVMDeveloper, Display, "--- Graph: [%ls/%ls]  - NumNodes : [%d]", *Graph->GetOuter()->GetName(), *Graph->GetName(), RepopulatePinsNodesData.Num());
#endif

				// Build the graph's old->new remap from the repopulate diff's RenamedRootPins (matched by argument Guid).
				for (const URigVMController::FRepopulatePinsNodeData& NodeData : RepopulatePinsNodesData)
				{
					if (NodeData.RenamedRootPins.IsEmpty() || NodeData.Node == nullptr)
					{
						continue;
					}

					const FString NodeNamePrefix = NodeData.Node->GetName() + TEXT(".");
					TMap<FString, FString>& GraphRenames = RenamedReferencePinPaths.FindOrAdd(Graph);

					for (const TPair<int32, int32>& Rename : NodeData.RenamedRootPins)
					{
						const FString OldName = NodeData.PreviousPinInfos[Rename.Key].Name.ToString();
						const FString NewName = NodeData.NewPinInfos[Rename.Value].Name.ToString();
						GraphRenames.Add(NodeNamePrefix + OldName, NodeNamePrefix + NewName);
					}
				}

				Controller->OrphanPins(RepopulatePinsNodesData);
				Controller->FastBreakLinkedPaths(LinkedPaths.FindChecked(Graph));
				Controller->RepopulatePins(RepopulatePinsNodesData);
			}
		}

		if (IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(GetOuter()))
		{
			ClientHost->SetupPinRedirectorsForBackwardsCompatibility();
		}
	}

	for (URigVMGraph* Graph : AllModelsLeavesFirst)
	{
		URigVMController* Controller = GetOrCreateController(Graph);
		TGuardValue<bool> GuardEditGraph(Graph->bEditable, true);
		FRigVMControllerNotifGuard NotifGuard(Controller, true);
		{
			URigVMController::FRestoreLinkedPathSettings Settings;
			Settings.bFollowCoreRedirectors = true;
			Settings.bRelayToOrphanPins = true;

			// Remap links for pins renamed while this graph was unloaded (pairs from above); others restore as-is.
			if (const TMap<FString, FString>* GraphRenames = RenamedReferencePinPaths.Find(Graph))
			{
				if (!GraphRenames->IsEmpty())
				{
					const TMap<FString, FString> RenamedRootPinPaths = *GraphRenames;
					TMap<FString, FRigVMController_PinPathRemapDelegate> RemapDelegates;
					for (const TPair<FString, FString>& Pair : RenamedRootPinPaths)
					{
						// Remaps are grouped per node, so key by the reference node's name.
						FString NodeName = Pair.Key;
						int32 DotIndex = INDEX_NONE;
						if (NodeName.FindChar(TEXT('.'), DotIndex))
						{
							NodeName = NodeName.Left(DotIndex);
						}
						RemapDelegates.FindOrAdd(NodeName);
					}
					for (TPair<FString, FRigVMController_PinPathRemapDelegate>& DelegatePair : RemapDelegates)
					{
						DelegatePair.Value = FRigVMController_PinPathRemapDelegate::CreateLambda(
							[RenamedRootPinPaths](const FString& InPinPath, bool bIsInput) -> FString
							{
								// Remap a renamed root pin path and any sub-pin path beneath it (e.g. "<node>.A.X").
								for (const TPair<FString, FString>& Pair : RenamedRootPinPaths)
								{
									if (InPinPath == Pair.Key)
									{
										return Pair.Value;
									}
									const FString OldPrefix = Pair.Key + TEXT(".");
									if (InPinPath.StartsWith(OldPrefix, ESearchCase::CaseSensitive))
									{
										return Pair.Value + InPinPath.Mid(Pair.Key.Len());
									}
								}
								return InPinPath;
							});
					}
					Settings.RemapDelegates = RemapDelegates;
				}
			}

			Controller->RestoreLinkedPaths(LinkedPaths.FindChecked(Graph), Settings);
		}

		for (URigVMNode* ModelNode : Graph->GetNodes())
		{
			Controller->RemoveUnusedOrphanedPins(ModelNode);
		}

		if (bIsPostLoad)
		{
			for (URigVMNode* ModelNode : Graph->GetNodes())
			{
				if (URigVMTemplateNode* TemplateNode = Cast<URigVMTemplateNode>(ModelNode))
				{
					TemplateNode->InvalidateCache();
					TemplateNode->PostLoad();
				}
				
				if (URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(ModelNode))
				{
					if (!VariableNode->GetVariableGuid().IsValid())
					{
						FName VarName = VariableNode->GetVariableName();
						Controller->RefreshVariableNode(VariableNode->GetFName(), VarName, VariableNode->GetCPPType(), VariableNode->GetCPPTypeObject(), false, false);
					}
				}
			}
		}

#if WITH_EDITOR

		if (bIsPostLoad)
		{
			for (URigVMNode* ModelNode : Graph->GetNodes())
			{
				if (URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(ModelNode))
				{
					if (!UnitNode->HasWildCardPin())
					{
						UScriptStruct* ScriptStruct = UnitNode->GetScriptStruct();
						if (ScriptStruct == nullptr)
						{
							Controller->FullyResolveTemplateNode(UnitNode, INDEX_NONE, false);
						}

						// Try to find a deprecated template
						if (UnitNode->GetScriptStruct() == nullptr && !UnitNode->TemplateNotation.IsNone())
						{
							// FindTemplate can return null when a TemplateNotation references a removed
							// deprecated template (asset is referring to a template that no longer exists).
							// The unresolved-node error path below will surface a useful message in that case.
							if (const FRigVMTemplate* Template = FRigVMRegistry::Get().FindTemplate(UnitNode->TemplateNotation, true))
							{
								FRigVMTemplate::FTypeMap TypeMap = UnitNode->GetTemplatePinTypeMap();

								int32 Permutation;
								if (Template->FullyResolve(TypeMap, Permutation))
								{
									const FRigVMFunction* Function = Template->GetPermutation(Permutation);
									UnitNode->ResolvedFunctionName = Function->GetName();
								}
							}
						}

						if (UnitNode->GetScriptStruct() == nullptr)
						{
							static constexpr TCHAR UnresolvedUnitNodeMessage[] = TEXT("Node %s could not be resolved.");
							Controller->ReportErrorf(UnresolvedUnitNodeMessage, *ModelNode->GetNodePath(true));
						}
					}
				}
				if (URigVMDispatchNode* DispatchNode = Cast<URigVMDispatchNode>(ModelNode))
				{
					if (DispatchNode->GetFactory() == nullptr)
					{
						static constexpr TCHAR UnresolvedDispatchNodeMessage[] = TEXT("Dispatch node %s has no factory..");
						Controller->ReportErrorf(UnresolvedDispatchNodeMessage, *ModelNode->GetNodePath(true));
					}
					else if (!DispatchNode->HasWildCardPin())
					{
						if (DispatchNode->GetResolvedFunction() == nullptr)
						{
							Controller->FullyResolveTemplateNode(DispatchNode, INDEX_NONE, false);
						}
						if (DispatchNode->GetResolvedFunction() == nullptr)
						{
							static constexpr TCHAR UnresolvedDispatchNodeMessage[] = TEXT("Node %s could not be resolved.");
							Controller->ReportErrorf(UnresolvedDispatchNodeMessage, *ModelNode->GetNodePath(true));
						}
					}
				}
			}
		}
#endif

	}
}

void FRigVMClient::RefreshVariableNodes(const TArray<FRigVMExternalVariable> InPublicVariables)
{
	TArray<URigVMGraph*> AllModels = GetModels();
	for(URigVMGraph* Model : AllModels)
	{
		URigVMController* Controller = GetOrCreateController(Model);
		TGuardValue<bool> DirtyGuard(Controller->bSuspendMarkingPackageDirty, true);
		for (URigVMNode* ModelNode : Model->GetNodes())
		{
			if (URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(ModelNode))
			{
				for (const FRigVMExternalVariable& PublicVariable : InPublicVariables)
				{
					if (VariableNode->GetVariableGuid() == PublicVariable.GetGuid())
					{
						FRigVMTemplateArgumentType Type = FRigVMRegistry::Get().GetType(PublicVariable.GetTypeIndex());
						Controller->RefreshVariableNode(VariableNode->GetFName(), PublicVariable.GetName(), Type.CPPType.ToString(), Type.CPPTypeObject, false, true);
					}
				}
			}
		}
	}
}

const TArray<TObjectPtr<URigVMGraph>>& FRigVMClient::GetModels() const
{
	return ExternalModelHost != nullptr ? ExternalModelHost->GetExternalModels() : Models;
}

TArray<URigVMGraph*> FRigVMClient::GetAllModels(bool bIncludeFunctionLibrary, bool bRecursive) const
{
	TArray<URigVMGraph*> AllModels = GetModels();
	if(bRecursive)
	{
		for(URigVMGraph* Model : GetModels())
		{
			AllModels.Append(Model->GetContainedGraphs(true /* recursive */));
		}
	}
	if(bIncludeFunctionLibrary && FunctionLibrary)
	{
		AllModels.Add(FunctionLibrary);
		if(bRecursive)
		{
			AllModels.Append(FunctionLibrary->GetContainedGraphs(true /* recursive */));
		}
	}
	return AllModels;
}

TArray<URigVMGraph*> FRigVMClient::GetAllModelsLeavesFirst(bool bIncludeFunctionLibrary) const
{
	TArray<URigVMGraph*> SortedModels = GetAllModels(bIncludeFunctionLibrary, true);
	URigVMController::SortGraphElementsByGraphDepth(SortedModels, true);
	return SortedModels;
}

URigVMController* FRigVMClient::GetController(int32 InIndex) const
{
	return GetController(GetModel(InIndex));
}

URigVMController* FRigVMClient::GetController(const FString& InNodePathOrName) const
{
	return GetController(GetModel(InNodePathOrName));
}

URigVMController* FRigVMClient::GetController(const URigVMGraph* InModel) const
{
	if(InModel == nullptr)
	{
		InModel = GetDefaultModel();
	}
	
	if(InModel)
	{
		const FSoftObjectPath Key(InModel);
		UE::TScopeLock Lock(ControllersLock);

		if(const TObjectPtr<URigVMController>* ExistingController = Controllers.Find(Key))
		{
			if  (!URigVMHost::IsGarbageOrDestroyed(ExistingController->Get()))
			{
				URigVMController* Existing = ExistingController->Get();
				// Identity compare, not path: the stale slot has the same FSoftObjectPath key but its
				// controller's graph is a different UObject. This happens when undo of a creation rolls
				// the original graph into the transient package and a fresh URigVMGraph is then allocated
				// at the same asset path. Defensive cleanup at the read site - see PurgeStaleController.
				if(Existing->GetGraph() == InModel)
				{
					return Existing;
				}
				PurgeStaleController(Key, Existing);
			}
		}
	}
	return nullptr;
}

URigVMController* FRigVMClient::GetController(const UObject* InEditorSideObject) const
{
	check(InEditorSideObject);

	if (InEditorSideObject->Implements<URigVMEditorSideObject>())
	{
		const IRigVMEditorSideObject* UserInterfaceGraph = Cast<IRigVMEditorSideObject>(InEditorSideObject);
		return GetController(UserInterfaceGraph->GetRigVMNodePath());
	}

	return nullptr;
}

URigVMController* FRigVMClient::GetOrCreateController(int32 InIndex)
{
	return GetOrCreateController(GetModel(InIndex));
}

URigVMController* FRigVMClient::GetOrCreateController(const FString& InNodePathOrName)
{
	return GetOrCreateController(GetModel(InNodePathOrName));
}

URigVMController* FRigVMClient::GetOrCreateController(const URigVMGraph* InModel)
{
	if(InModel == nullptr)
	{
		InModel = GetDefaultModel();
	}

	if(InModel)
	{
		if(URigVMController* Controller = GetController(InModel))
		{
			if (IsValid(Controller))
			{
				// We associate controllers to graphs via soft path, so they can match newly created graphs
				// If this happens make sure the graph is correctly bound to the controller
				if (!InModel->ModifiedEvent.IsBound())
				{
					const_cast<URigVMGraph*>(InModel)->OnModified().AddUObject(Controller, &URigVMController::HandleModifiedEvent);
				}
				return Controller;
			}
		}
		return CreateController(InModel);
	}
	return nullptr; 
}

URigVMController* FRigVMClient::GetOrCreateController(const UObject* InEditorSideObject)
{
	check(InEditorSideObject);

	if (InEditorSideObject->Implements<URigVMEditorSideObject>())
	{
		const IRigVMEditorSideObject* UserInterfaceGraph = Cast<IRigVMEditorSideObject>(InEditorSideObject);
		return GetOrCreateController(UserInterfaceGraph->GetRigVMNodePath());
	}

	return nullptr;
}

URigVMController* FRigVMClient::GetControllerByName(const FString InGraphName) const
{
	if (InGraphName.IsEmpty())
	{
		if (const URigVMGraph* DefaultModel = GetDefaultModel())
		{
			return GetController(DefaultModel);
		}
	}

	for (const URigVMGraph* Graph : GetAllModels(true, true))
	{
		if (Graph->GetName() == InGraphName || Graph->GetGraphName() == InGraphName)
		{
			return GetController(Graph);
		}
	}

	return nullptr;
}

bool FRigVMClient::RemoveController(const URigVMGraph* InModel)
{
	UE::TScopeLock Lock(ControllersLock);

	if(InModel == nullptr)
	{
		InModel = GetDefaultModel();
	}
	
	const FSoftObjectPath Key(InModel);
	
	URigVMController* Controller = nullptr;
	bool bSuccess = false;
	if(const TObjectPtr<URigVMController>* ExistingController = Controllers.Find(Key))
	{
		bSuccess = true;
		Controller = ExistingController->Get();
	}

	PurgeStaleController(Key, Controller);
	return bSuccess;
}

void FRigVMClient::PurgeStaleController(const FSoftObjectPath& Key, URigVMController* StaleController) const
{
	// Caller owns ControllersLock. Evicts the slot from the map first so any reentrant lookup that fires
	// from the teardown ops below misses cleanly (rather than seeing a controller in mid-destruction), then
	// tears down the orphan if one was supplied. The garbage/null checks live here so callers can pass any
	// controller pointer without thinking about it - this helper is the single source of truth for the
	// "drop a slot and tear its controller down" sequence.
	Controllers.Remove(Key);
	if (StaleController && !URigVMHost::IsGarbageOrDestroyed(StaleController))
	{
		StaleController->OnModified().Clear();
		StaleController->SetActionStack(nullptr);
		StaleController->Rename(nullptr, GetTransientPackage(),
			REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional);
		StaleController->RemoveFromRoot();
		StaleController->MarkAsGarbage();
	}
}

URigVMGraph* FRigVMClient::AddModel(const FString InName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	const FString DesiredName = FString::Printf(TEXT("%s %s"), FRigVMClient::RigVMModelPrefix, *InName);
	return AddModel(*DesiredName, bSetupUndoRedo);
}

URigVMGraph* FRigVMClient::AddModel(const FName& InName, bool bSetupUndoRedo, const FObjectInitializer* ObjectInitializer, bool bCreateController)
{
	check(DefaultSchemaClass);

	URigVMGraph* NewModel = CreateModel(InName, DefaultSchemaClass, bSetupUndoRedo, GetOuter(), ObjectInitializer, bCreateController);
	AddModel(NewModel, bCreateController);
	return NewModel;
}

URigVMGraph* FRigVMClient::AddModel(const FName& InName, TSubclassOf<URigVMSchema> InSchemaClass, bool bSetupUndoRedo, const FObjectInitializer* ObjectInitializer, bool bCreateController)
{
	URigVMGraph* NewModel = CreateModel(InName, InSchemaClass, bSetupUndoRedo, GetOuter(), ObjectInitializer, bCreateController);
	AddModel(NewModel, bCreateController);
	return NewModel;
}

URigVMGraph* FRigVMClient::CreateModel(const FName& InName, TSubclassOf<URigVMSchema> InSchemaClass, bool bSetupUndoRedo, UObject* InOuter, const FObjectInitializer* ObjectInitializer, bool bCreateController)
{
	check(InSchemaClass);

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> Transaction;
	if(bSetupUndoRedo)
	{
		Transaction = MakeShared<FScopedTransaction>(NSLOCTEXT("RigVMClient", "AddModel", "Add new root graph"));
		InOuter->Modify();
	}
#endif

	const FName SafeGraphName = GetUniqueName(InName);
	URigVMGraph* Model = nullptr;
	if(ObjectInitializer)
	{
		Model = ObjectInitializer->CreateDefaultSubobject<URigVMGraph>(InOuter, SafeGraphName);
	}
	else
	{
		Model = NewObject<URigVMGraph>(InOuter, SafeGraphName);
	}

	Model->SetSchemaClass(InSchemaClass);

	if(bSetupUndoRedo)
	{
		InOuter->Modify();
		UndoRedoIndex++;

		FRigVMClientAction Action;
		Action.Type = ERigVMClientAction::ERigVMClientAction_AddModel;
		Action.NodePath = Model->GetNodePath();
		UndoStack.Push(Action);
		RedoStack.Reset();
	}
	return Model;
}

TObjectPtr<URigVMGraph> FRigVMClient::CreateContainedGraphModel(URigVMCollapseNode* CollapseNode, const FName& Name)
{
	TObjectPtr<URigVMGraph> Model = nullptr;

	check(CollapseNode);

	if (ExternalModelHost != nullptr)
	{
		Model = ExternalModelHost->CreateContainedGraphModel(CollapseNode, Name);
	}
	else
	{
		Model = NewObject<URigVMGraph>(CollapseNode, Name);

		// keep schema from collapse node graph, if exists
		if (CollapseNode->GetGraph() != nullptr && CollapseNode->GetGraph()->GetSchema() != nullptr)
		{
			Model->SetSchemaClass(CollapseNode->GetGraph()->GetSchema()->GetClass());
		}
		else
		{
			Model->SetSchemaClass(GetDefaultSchemaClass());
		}
	}

	return Model;
}

void FRigVMClient::AddModel(URigVMGraph* InModel, bool bCreateController)
{
	check(InModel);

	if(InModel->IsA<URigVMFunctionLibrary>())
	{
		check(FunctionLibrary == nullptr);
		FunctionLibrary = Cast<URigVMFunctionLibrary>(InModel);
	}
	else
	{
		if(ExternalModelHost == nullptr)
		{
			Models.Add(InModel);
		}
	}

	if(InModel->GetSchemaClass() == nullptr)
	{
		InModel->SetSchemaClass(GetDefaultSchemaClass());
	}

	InModel->SetExecuteContextStruct(InModel->GetSchema()->GetExecuteContextStruct());

	if(bCreateController)
	{
		CreateController(InModel);
	}

	if(InModel->IsA<URigVMFunctionLibrary>())
	{
		for(URigVMGraph* Model : GetModels())
		{
			Model->SetDefaultFunctionLibrary(FunctionLibrary);
		}
		InModel->SetDefaultFunctionLibrary(FunctionLibrary);
	}
	else if(FunctionLibrary)
	{
		InModel->SetDefaultFunctionLibrary(FunctionLibrary);
	}

	if (GetOuter()->Implements<URigVMClientHost>())
	{
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(GetOuter());
		ClientHost->HandleRigVMGraphAdded(this, InModel->GetNodePath());
	}
		
	NotifyOuterOfPropertyChange();

}

URigVMFunctionLibrary* FRigVMClient::GetOrCreateFunctionLibrary(bool bSetupUndoRedo, const FObjectInitializer* ObjectInitializer, bool bCreateController)
{
	check(DefaultSchemaClass);
	return GetOrCreateFunctionLibrary(DefaultSchemaClass, bSetupUndoRedo, ObjectInitializer, bCreateController);
}

void FRigVMClient::SetGetFunctionHostObjectPathDelegate(URigVMFunctionLibrary* InFunctionLibrary)
{
	if (GetOuter()->Implements<URigVMClientHost>())
	{
		if (IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(GetOuter()))
		{
			TWeakObjectPtr<UObject> WeakClientHost = Cast<UObject>(ClientHost);
			InFunctionLibrary->GetFunctionHostObjectPathDelegate.BindLambda([WeakClientHost]() -> const FSoftObjectPath
				{
					if (WeakClientHost.IsValid())
					{
						if (IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(WeakClientHost.Get()))
						{
							return ClientHost->GetRigVMGraphFunctionHost().GetObject();
						}
					}
					return nullptr;
				});
		}
	}
};

URigVMFunctionLibrary* FRigVMClient::GetOrCreateFunctionLibrary(TSubclassOf<URigVMSchema> InSchemaClass, bool bSetupUndoRedo, const FObjectInitializer* ObjectInitializer, bool bCreateController)
{
	if(FunctionLibrary)
	{
		if (!FunctionLibrary->GetFunctionHostObjectPathDelegate.IsBound())
		{
			SetGetFunctionHostObjectPathDelegate(FunctionLibrary);
		}
		return FunctionLibrary;
	}
	
#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> Transaction;
	if(bSetupUndoRedo)
	{
		Transaction = MakeShared<FScopedTransaction>(NSLOCTEXT("RigVMClient", "AddModel", "Add new root graph"));
		GetOuter()->Modify();
	}
#endif

	static constexpr TCHAR FunctionLibraryName[] = TEXT("RigVMFunctionLibrary");
	const FName SafeGraphName = GetUniqueName(FunctionLibraryName);
	URigVMFunctionLibrary* NewFunctionLibrary = nullptr;
	if(ObjectInitializer)
	{
		NewFunctionLibrary = ObjectInitializer->CreateDefaultSubobject<URigVMFunctionLibrary>(GetOuter(), SafeGraphName);
	}
	else
	{
		NewFunctionLibrary = NewObject<URigVMFunctionLibrary>(GetOuter(), SafeGraphName);
	}

	NewFunctionLibrary->SetSchemaClass(InSchemaClass);

	if (!NewFunctionLibrary->GetFunctionHostObjectPathDelegate.IsBound())
	{
		SetGetFunctionHostObjectPathDelegate(NewFunctionLibrary);
	}

	AddModel(NewFunctionLibrary, bCreateController);
	return NewFunctionLibrary;
}

TArray<FName> FRigVMClient::GetEntryNames(UScriptStruct* InUnitScriptStructFilter) const
{
	TArray<FName> EntryNames;
	for(const URigVMGraph* Model : GetModels())
	{
		for(const URigVMNode* Node : Model->GetNodes())
		{
			// Filter out unit nodes that are not of the specified type
			if(InUnitScriptStructFilter != nullptr)
			{
				if(const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node))
				{
					UScriptStruct* ScriptStruct = UnitNode->GetScriptStruct();
					if(ScriptStruct == nullptr || !ScriptStruct->IsChildOf(InUnitScriptStructFilter))
					{
						continue;
					}
				}
			}

			const FName EntryName = Node->GetEventName();
			if(!EntryName.IsNone())
			{
				EntryNames.Add(EntryName);
			}
		}
	}
	return EntryNames;
}

UScriptStruct* FRigVMClient::GetDefaultExecuteContextStruct() const
{
	check(GetDefaultSchema());
	return GetDefaultSchema()->GetExecuteContextStruct();
}

void FRigVMClient::SetDefaultExecuteContextStruct(UScriptStruct* InExecuteContextStruct)
{
	GetDefaultSchema()->SetExecuteContextStruct(InExecuteContextStruct);
}

URigVMGraph* FRigVMClient::GetFocusedModel() const
{
#if WITH_EDITOR
	if (OnGetFocusedGraph().IsBound())
	{
		return OnGetFocusedGraph().Execute();
	}
#endif

	return GetDefaultModel();
}

bool FRigVMClient::RemoveModel(FString InName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	return RemoveModel(InName, bSetupUndoRedo);
}

bool FRigVMClient::RemoveModel(const FString& InNodePathOrName, bool bSetupUndoRedo)
{
	if(URigVMGraph* Model = GetModel(InNodePathOrName))
	{
		UObject* ModelOuter = Model->GetOuter();
		check(ModelOuter);
		
		if(Model == GetDefaultModel() && !bDefaultModelCanBeRemoved)
		{
#if WITH_EDITOR
			static constexpr TCHAR Message[] = TEXT("Cannot remove the default model.");
			FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, Message, *FString());
#endif
			return false;
		}

		if(Model == FunctionLibrary)
		{
#if WITH_EDITOR
			static constexpr TCHAR Message[] = TEXT("Cannot remove the function library.");
			FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, Message, *FString());
#endif
			return false;
		}

#if WITH_EDITOR
		TSharedPtr<FScopedTransaction> Transaction;
		if(bSetupUndoRedo)
		{
			Transaction = MakeShared<FScopedTransaction>(NSLOCTEXT("RigVMClient", "RemoveModel", "Remove a root graph"));
			ModelOuter->Modify();
		}
#endif

		if (GetOuter()->Implements<URigVMClientHost>())
		{
			IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(GetOuter());
			ClientHost->HandleRigVMGraphRemoved(this, InNodePathOrName);
		}

		if(bSetupUndoRedo)
		{
			ModelOuter->Modify();
			UndoRedoIndex++;

			FRigVMClientAction Action;
			Action.Type = ERigVMClientAction_RemoveModel;
			Action.NodePath = Model->GetNodePath();
			UndoStack.Push(Action);
			RedoStack.Reset();
		}

		// clean up the model
		if(ExternalModelHost == nullptr)
		{
			verify(Models.Remove(Model));
		}
		else
		{
			// Should have already been removed from external models
			verify(!ExternalModelHost->GetExternalModels().Contains(Model));
		}

		NotifyOuterOfPropertyChange();
		return true;
	}
	return false;
}

FName FRigVMClient::RenameModel(const FString& InNodePathOrName, const FName& InNewName, bool bSetupUndoRedo)
{
	if(URigVMGraph* Model = GetModel(InNodePathOrName))
	{
		if(Model == FunctionLibrary)
		{
#if WITH_EDITOR
			static constexpr TCHAR Message[] = TEXT("Cannot rename the function library.");
			FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, Message, *FString());
#endif
			return NAME_None;
		}

		if(Model->GetFName() == InNewName)
		{
			return InNewName;
		}

#if WITH_EDITOR
		TSharedPtr<FScopedTransaction> Transaction;
		if(bSetupUndoRedo)
		{
			Transaction = MakeShared<FScopedTransaction>(NSLOCTEXT("RigVMClient", "RenameModel", "Rename a root graph"));
		}
#endif

		const FString OldNodePath = Model->GetNodePath();
		const FName SafeNewName = GetUniqueName(InNewName);
		const FSoftObjectPath OldKey(Model);
		FString NewNodePath;

		{
			UE::TScopeLock Lock(ControllersLock);
			TObjectPtr<URigVMController>* Controller = Controllers.Find(Model);
			Model->Rename(*SafeNewName.ToString(), nullptr, REN_DontCreateRedirectors | REN_AllowPackageLinkerMismatch);
			NewNodePath = Model->GetNodePath();
			if (Controller)
			{
				Controllers.Add(Model, *Controller);
				Controllers.Remove(OldKey);
			}
		}

		if(bSetupUndoRedo)
		{
			GetOuter()->Modify();
			UndoRedoIndex++;

			FRigVMClientAction Action;
			Action.Type = ERigVMClientAction_RenameModel;
			Action.NodePath = OldNodePath;
			Action.OtherNodePath = NewNodePath;
			// Record the slot the model occupies in Models[] so PostTransacted can rebind it
			// back to the exact slot if the FPersistentObjectRef-by-name restore nulled it out.
			Action.ModelIndex = (ExternalModelHost == nullptr) ? Models.IndexOfByKey(Model) : INDEX_NONE;
			UndoStack.Push(Action);
			RedoStack.Reset();
		}

		if (GetOuter()->Implements<URigVMClientHost>())
		{
			IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(GetOuter());
			ClientHost->HandleRigVMGraphRenamed(this, OldNodePath, NewNodePath);
		}
		
		NotifyOuterOfPropertyChange();
		return SafeNewName;
	}

	return NAME_None;
}

void FRigVMClient::PostTransacted(const FTransactionObjectEvent& TransactionEvent)
{
	IRigVMClientHost* ClientHost = CastChecked<IRigVMClientHost>(GetOuter());

	if (TransactionEvent.GetEventType() == ETransactionObjectEventType::UndoRedo)
	{
		auto PerformAction = [this, ClientHost](const FRigVMClientAction& InAction, bool bUndo)
		{
			switch(InAction.Type)
			{
				case ERigVMClientAction_AddModel:
				case ERigVMClientAction_RemoveModel:
				{
					if(InAction.Type == ERigVMClientAction_RemoveModel)
					{
						bUndo = !bUndo;
					}
						
					if(URigVMGraph* Model = GetModel(InAction.NodePath))
					{
						if(bUndo)
						{
							ClientHost->HandleRigVMGraphRemoved(this, InAction.NodePath);
						}
						else
						{
							URigVMController* Controller = GetOrCreateController(Model);
							ClientHost->HandleRigVMGraphAdded(this, InAction.NodePath);
							if(Controller)
							{
								Controller->ResendAllNotifications();
							}
						}
					}
					break;
				}
				case ERigVMClientAction_RenameModel:
				{
					// Why this branch repairs Models[] instead of just calling RenameModel:
					//
					// The default URigVMGraph (and the URigVMFunctionLibrary) carry
					// RF_DefaultSubObject. The transaction system serializes RF_DefaultSubObject
					// references by FName - the captured name is the graph's name at outer-Modify
					// time, and resolution on undo/redo goes through StaticFindObjectFast(Outer, Name)
					// (see FPersistentObjectRef in CoreUObject/Public/Misc/TransactionCommon.h).
					//
					// FRigVMClient::RenameModel updates the graph's FName but does NOT touch the
					// captured snapshot. So on undo/redo, each pass leaves the graph at the OPPOSITE
					// name from what's captured, the name lookup fails, and Models[i] is restored
					// as nullptr. The graph itself is fine - only the array slot is bad.
					//
					// We do NOT call FRigVMClient::RenameModel(...) here because:
					//   - It looks the graph up via GetModel(), which iterates Models[]. The slot
					//     we need is exactly the nullptr one, so GetModel() returns nullptr.
					//   - It calls UObject::Rename without REN_NonTransactional, which would push
					//     another FObjectRecord into the in-flight transaction we're applying.
					//   - It routes the new name through GetUniqueName, which would mangle the
					//     target name we need to restore exactly.
					//
					// We DO rename the graph here directly via UObject::Rename when its current FName
					// isn't already TargetName. In some cases a prior step in FTransaction::Apply has
					// already restored the name; the GetFName() != TargetName guard makes our Rename
					// a no-op in that case.
					//
					// Steps:
					//   (1) Find the graph directly via StaticFindObjectFast on the outer (bypassing
					//       Models[], which may have a nullptr slot). Try SourceName first; fall
					//       back to TargetName for the already-renamed case.
					//   (2) Rename it to TargetName if it isn't already there. REN_NonTransactional
					//       so we don't pollute the in-flight transaction; REN_DoNotDirty because
					//       undo/redo isn't a user edit.
					//   (3) Repair Models[]: rebind to the EXACT slot recorded with the action
					//       (InAction.ModelIndex). Picking the first nullptr would corrupt the
					//       array order when two slots are simultaneously nullptr (e.g. two root
					//       renames inside a single outer transaction during redo).
					//   (4) Rekey the Controllers map. Look up by graph pointer (not by precomputed
					//       FSoftObjectPath), matching OnCollapseNodeRenamed. The map's existing
					//       key may not match the graph's current path.
					//   (5) Fire HandleRigVMGraphRenamed for UI / EdGraph sync.
					const FString SourcePath = bUndo ? InAction.OtherNodePath : InAction.NodePath;
					const FString TargetPath = bUndo ? InAction.NodePath : InAction.OtherNodePath;
					FString TargetNameStr = TargetPath;
					TargetNameStr.Split(TEXT("|"), nullptr, &TargetNameStr, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
					TargetNameStr.RemoveFromEnd(TEXT("::"));
					FString SourceNameStr = SourcePath;
					SourceNameStr.Split(TEXT("|"), nullptr, &SourceNameStr, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
					SourceNameStr.RemoveFromEnd(TEXT("::"));
					const FName SourceName(*SourceNameStr);
					const FName TargetName(*TargetNameStr);

					UObject* OuterObject = GetOuter();
					URigVMGraph* RenamedModel =
						Cast<URigVMGraph>(StaticFindObjectFast(URigVMGraph::StaticClass(), OuterObject, SourceName));
					if (RenamedModel == nullptr)
					{
						// Graph is already at TargetName (a prior step in Apply renamed it).
						RenamedModel =
							Cast<URigVMGraph>(StaticFindObjectFast(URigVMGraph::StaticClass(), OuterObject, TargetName));
					}
					if (RenamedModel == nullptr)
					{
						UE_LOGF(LogRigVMDeveloper, Warning,
							"FRigVMClient::PostTransacted: failed to locate root graph by SourceName='%ls' or TargetName='%ls' under outer '%ls' during %s; skipping repair.",
							*SourceNameStr, *TargetNameStr, *GetNameSafe(OuterObject), bUndo ? "undo" : "redo");
						break;
					}

					if (RenamedModel->GetFName() != TargetName)
					{
						RenamedModel->Rename(
							*TargetNameStr,
							nullptr,
							REN_DontCreateRedirectors | REN_AllowPackageLinkerMismatch | REN_NonTransactional | REN_DoNotDirty);
					}

					// Repair Models[]: the FPersistentObjectRef-by-name lookup may have left a slot
					// nullptr (see comment above). Use the slot index recorded with the action so
					// we rebind to the EXACT slot (otherwise multi-rename transactions where two
					// slots are nullptr at once can swap their order).
					if (ExternalModelHost == nullptr)
					{
						const bool bAlreadyInArray = Models.Contains(RenamedModel);
						if (!bAlreadyInArray && Models.IsValidIndex(InAction.ModelIndex) && Models[InAction.ModelIndex] == nullptr)
						{
							Models[InAction.ModelIndex] = RenamedModel;
						}
					}

					// Rekey Controllers map. Look up by graph pointer rather than by a precomputed
					// FSoftObjectPath: the entry's key is whatever path the graph had when RenameModel
					// (or a prior PostTransacted pass) last rekeyed it, and that may not match the
					// graph's current path. Same idiom as OnCollapseNodeRenamed.
					{
						UE::TScopeLock Lock(ControllersLock);
						FSoftObjectPath StaleKey;
						TObjectPtr<URigVMController> ControllerForGraph = nullptr;
						for (const TPair<FSoftObjectPath, TObjectPtr<URigVMController>>& Pair : Controllers)
						{
							if (Pair.Value && Pair.Value->GetGraph() == RenamedModel)
							{
								StaleKey = Pair.Key;
								ControllerForGraph = Pair.Value;
								break;
							}
						}
						if (ControllerForGraph)
						{
							const FSoftObjectPath LiveKey(RenamedModel);
							if (StaleKey != LiveKey)
							{
								Controllers.Add(LiveKey, ControllerForGraph);
								Controllers.Remove(StaleKey);
							}
						}
					}

					ClientHost->HandleRigVMGraphRenamed(this, SourcePath, TargetPath);
					break;
				}
			}
		};
		
		while(UndoStack.Num() != UndoRedoIndex)
		{
			// do we need to undo - or redo?
			if(UndoStack.Num() > UndoRedoIndex)
			{
				FRigVMClientAction Action = UndoStack.Pop();
				PerformAction(Action, true);
				RedoStack.Push(Action);
			}
			else
			{
				FRigVMClientAction Action = RedoStack.Pop();
				PerformAction(Action, false);
				UndoStack.Push(Action);
			}
		}
	}
}

void FRigVMClient::OnCollapseNodeRenamed(const URigVMCollapseNode* InCollapseNode)
{
	UE::TScopeLock Lock(ControllersLock);

	TMap<FSoftObjectPath, TObjectPtr<URigVMController>> OldControllers = Controllers;
	for(const TPair<FSoftObjectPath, TObjectPtr<URigVMController>>& Pair : OldControllers)
	{
		if(URigVMController* Controller = Pair.Value)
		{
			if(const URigVMGraph* Graph = Controller->GetGraph())
			{
				if(Graph->IsInOuter(InCollapseNode))
				{
					const FSoftObjectPath& OldObjectPath = Pair.Key;
					const FSoftObjectPath NewObjectPath(Graph);

					if(OldObjectPath != NewObjectPath)
					{
						Controllers.Add(NewObjectPath, Controller);
						Controllers.Remove(OldObjectPath);
					}
				}
			}
		}
	}
}

void FRigVMClient::OnCollapseNodeRemoved(const URigVMCollapseNode* InCollapseNode)
{
	UE::TScopeLock Lock(ControllersLock);
	
	TMap<FSoftObjectPath, TObjectPtr<URigVMController>> OldControllers = Controllers;
	for(const TPair<FSoftObjectPath, TObjectPtr<URigVMController>>& Pair : OldControllers)
	{
		if(URigVMController* Controller = Pair.Value)
		{
			if(const URigVMGraph* Graph = Controller->GetGraph())
			{
				if(Graph->IsInOuter(InCollapseNode))
				{
					RemoveController(Graph);
				}
			}
		}
	}
}

URigVMNode* FRigVMClient::FindNode(const FString& InNodePathOrName) const
{
	for(const URigVMGraph* Model : GetModels())
	{
		if(URigVMNode* Node = Model->FindNode(InNodePathOrName))
		{
			return Node;
		}
	}
	if(FunctionLibrary)
	{
		return FunctionLibrary->FindNode(InNodePathOrName);
	}
	return nullptr;
}

URigVMPin* FRigVMClient::FindPin(const FString& InPinPath) const
{
	for(const URigVMGraph* Model : GetModels())
	{
		if(URigVMPin* Pin = Model->FindPin(InPinPath))
		{
			return Pin;
		}
	}
	if(FunctionLibrary)
	{
		return FunctionLibrary->FindPin(InPinPath);
	}
	return nullptr;
}

UObject* FRigVMClient::GetOuter() const
{
	UE::TScopeLock Lock(OuterClientHostLock);

	// Return the outer client host even while it is flagged as garbage, so a new transactional host reaches it when the transaction serializes it.
	constexpr bool bEvenIfGarbage = true;
	UObject* Outer = OuterClientHost.Get(bEvenIfGarbage);
	check(Outer);
	return Outer;
}

FProperty* FRigVMClient::GetOuterClientProperty() const
{
	return GetOuter()->GetClass()->FindPropertyByName(OuterClientPropertyName);
}

void FRigVMClient::NotifyOuterOfPropertyChange(EPropertyChangeType::Type ChangeType) const
{
	if(bSuspendNotifications)
	{
		return;
	}
	FProperty* Property = GetOuterClientProperty();
	FPropertyChangedEvent PropertyChangedEvent(Property, ChangeType);
	GetOuter()->PostEditChangeProperty(PropertyChangedEvent);
}

URigVMController* FRigVMClient::CreateController(const URigVMGraph* InModel)
{
	const FSoftObjectPath Key(InModel);
	URigVMController* Controller = nullptr;

	{
		UE::TScopeLock Lock(ControllersLock);

		// check one more time if this controller already exists. given we are now deploying locks
		// this is important to avoid double registration of controllers.
		if(const TObjectPtr<URigVMController>* ExistingController = Controllers.Find(Key))
		{
			if  (!URigVMHost::IsGarbageOrDestroyed(ExistingController->Get()))
			{
				URigVMController* Existing = ExistingController->Get();
				if(Existing->GetGraph() == InModel)
				{
					return Existing;
				}
				// Stale slot - see PurgeStaleController. FindOrAdd below re-inserts under the same key.
				PurgeStaleController(Key, Existing);
			}
		}

		static const FString ControllerNameSuffix = TEXT("_Controller");
		const FString ModelName = InModel ? InModel->GetName() : TEXT("__NullGraph");

		// Cut ModelName so the controller name keeps ControllerNameSuffix within URigVMSchema::GetMaxNameLength()
		const FString ControllerName = ModelName.Left(URigVMSchema::GetMaxNameLength() - ControllerNameSuffix.Len()) + ControllerNameSuffix;
		const FName SafeControllerName = GetUniqueName(*ControllerName);
		
		Controller = NewObject<URigVMController>(GetOuter(), ControllerClass, SafeControllerName);
		Controllers.FindOrAdd(Key, nullptr) = Controller;
		if(InModel && InModel->GetSchemaClass() != nullptr)
		{
			Controller->SetSchemaClass(InModel->GetSchemaClass());
		}
		else
		{
			check(DefaultSchemaClass);
			Controller->SetSchemaClass(DefaultSchemaClass);
		}

		Controller->SetActionStack(GetOrCreateActionStack());
		if(InModel)
		{
			Controller->SetGraph((URigVMGraph*)InModel);
		}
	}

	check(Controller);
	
	Controller->OnModified().AddLambda([this](ERigVMGraphNotifType InNotifType, URigVMGraph* InGraph, UObject* InSubject)
	{
		HandleGraphModifiedEvent(InNotifType, InGraph, InSubject);
	});

	if (GetOuter()->Implements<URigVMClientHost>())
	{
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(GetOuter());
		ClientHost->HandleConfigureRigVMController(this, Controller);
	}

	if(InModel)
	{
		Controller->RemoveStaleNodes();
	}
	return Controller;
}

URigVMActionStack* FRigVMClient::GetOrCreateActionStack()
{
	if(UObject* Outer = GetOuter())
	{
		if (ActionStack && ActionStack->GetOuter() != Outer)
		{
			ResetActionStack();
		}
		
		if(ActionStack == nullptr)
		{
			ActionStack = NewObject<URigVMActionStack>(Outer, TEXT("ActionStack"));
		}
	}
	return ActionStack;
}

void FRigVMClient::ResetActionStack()
{
	DestroyObject(ActionStack);
	ActionStack = nullptr;
}

FName FRigVMClient::GetUniqueName(const FName& InDesiredName) const
{
	return GetUniqueName(GetOuter(), InDesiredName);
}

FName FRigVMClient::GetUniqueName(UObject* InOuter, const FName& InDesiredName)
{
	return URigVMSchema::GetUniqueName(*InDesiredName.ToString(), [InOuter](const FName& InName) -> bool
	{
		return FindObjectWithOuter(InOuter, nullptr, InName) == nullptr; 
	}, false, true);
}

void FRigVMClient::DestroyObject(UObject* InObject)
{
	if(InObject)
	{
		static int32 ObjectIndexToBeDestroyed = 0;
		static constexpr TCHAR ObjectNameFormat[] = TEXT("RigVMClient_ObjectToBeDestroyed_%d");
		const FString NewObjectName = FString::Printf(ObjectNameFormat, ObjectIndexToBeDestroyed++);
		InObject->Rename(*NewObjectName, GetTransientPackage(), REN_DontCreateRedirectors);
		if(!InObject->IsRooted())
		{
			InObject->MarkAsGarbage();
		}
	}
}

uint32 FRigVMClient::GetStructureHash() const
{
	uint32 Hash = 0;
	const TArray<URigVMGraph*> ModelsAndFunctionLibrary = GetAllModels(true, true);
	for(const URigVMGraph* Model : ModelsAndFunctionLibrary)
	{
		Hash = HashCombine(Hash, Model->GetStructureHash());
	}
	return Hash;
}

uint32 FRigVMClient::GetSerializedStructureHash() const
{
	uint32 Hash = 0;
	const TArray<URigVMGraph*> ModelsAndFunctionLibrary = GetAllModels(true, true);
	for(const URigVMGraph* Model : ModelsAndFunctionLibrary)
	{
		Hash = HashCombine(Hash, Model->GetSerializedStructureHash());
	}
	return Hash;
}

FRigVMClientPatchResult FRigVMClient::PatchModelsOnLoad()
{
	FRigVMClientPatchResult Result;
	
	TArray<URigVMGraph*> AllModels = GetAllModelsLeavesFirst(true);
	TGuardValue<bool> ClientIgnoreModificationsGuard(bIgnoreModelNotifications, true);
	for(URigVMGraph* Model : AllModels)
	{
		Model->ConditionalPostLoad();

		// Temporary hack until we manage to allow multiple schemas inside a FRigVMClient
		if (GetDefaultSchemaClass()->GetDefaultObject<URigVMSchema>()->ShouldPatchGraphSchema())
		{
			Model->SetSchemaClass(GetDefaultSchemaClass());
		}
		
		URigVMController* Controller = GetOrCreateController(Model);

		// a model reloaded into an existing controller skips both URigVMGraph::PostLoad and the
		// sweep GetOrCreateController performs on creation
		Controller->RemoveStaleNodes();

		TGuardValue<bool> GuardSuspendTemplateComputation(Controller->bSuspendTemplateComputation, true);
		TGuardValue<bool> GuardIsTransacting(Controller->bIsTransacting, true);
		{
			FRigVMDefaultValueTypeGuard DefaultValueTypeGuard(Controller, ERigVMPinDefaultValueType::KeepValueType);
			Result.Merge(Controller->PatchPinGuidInCollapseNodes());
			Result.Merge(Controller->PatchLocalVariableTypes());
			Result.Merge(Controller->PatchRerouteNodesOnLoad());
			Result.Merge(Controller->PatchUnitNodesOnLoad());
			Result.Merge(Controller->PatchDispatchNodesOnLoad());
			Result.Merge(Controller->PatchBranchNodesOnLoad());
			Result.Merge(Controller->PatchIfSelectNodesOnLoad());
			Result.Merge(Controller->PatchArrayNodesOnLoad());
			Result.Merge(Controller->PatchReduceArrayFloatDoubleConvertsionsOnLoad());
			Result.Merge(Controller->PatchInvalidLinksOnWildcards());
			Result.Merge(Controller->PatchExecutePins());
			Result.Merge(Controller->PatchLazyPins());
			Result.Merge(Controller->PatchConstantPins());
			Result.Merge(Controller->PatchUserDefinedStructPinNames());
			Result.Merge(Controller->PatchExternalVariablesToArguments(/*bInSetupUndoRedo=*/ false, /*bInBindCallInputVariables=*/ true));
		
			if (URigVMCollapseNode* CollapseNode = Model->GetTypedOuter<URigVMCollapseNode>())
			{
				Result.Merge(Controller->PatchFunctionsWithInvalidReturnPaths());
			}
		}
		Result.Merge(Controller->PatchPinDefaultValues());
	}

	// Self-heal the per-function FunctionGuid on CollapseNodes saved before it existed.
	Result.Merge(PatchFunctionGuidsOnLoad());

	return Result;
}

FRigVMClientPatchResult FRigVMClient::PatchFunctionGuidsOnLoad()
{
	FRigVMClientPatchResult Result;
	// Only collapse nodes directly in the library are function definitions; others must stay GUID-free.
	if (URigVMFunctionLibrary* Library = GetFunctionLibrary())
	{
		for (URigVMNode* Node : Library->GetNodes())
		{
			URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(Node);
			if (CollapseNode == nullptr)
			{
				continue;
			}
			// Stamp a deterministic FunctionGuid (from the stable Host+Node path) when missing. Don't dirty the
			// package: the stamp is identical every load, so dirtying would churn checkout; it persists on next save.
			const bool bHadValidGuid = CollapseNode->GetFunctionGuid().IsValid();
			CollapseNode->BootstrapFunctionGuidIfNeeded();
			if (!bHadValidGuid && CollapseNode->GetFunctionGuid().IsValid())
			{
				// Informational only; deliberately does not set bRequiresToMarkPackageDirty.
				Result.bChangedContent = true;
			}
		}

#if WITH_EDITOR
		// Pasting a function used to keep the source's FunctionGuid, leaving sibling functions that share one
		// identity. The function store is keyed by Guid, so keep it on the original and re-guid the copies.
		// Only this load's splits; a host-less client never consumes the list. Kept while a rebuild is still pending
		// (a mid-remap pass skipped it), since the Guids are already split and would not be found again.
		if (!bFunctionStoreRebuildPending)
		{
			ReGuidedSharedFunctionGuids.Reset();
		}
		TMap<FGuid, TArray<URigVMCollapseNode*>> FunctionsByGuid;
		for (URigVMNode* Node : Library->GetNodes())
		{
			URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(Node);
			if (CollapseNode && CollapseNode->GetFunctionGuid().IsValid())
			{
				FunctionsByGuid.FindOrAdd(CollapseNode->GetFunctionGuid()).Add(CollapseNode);
			}
		}

		const FString LiveHostPath = FSoftObjectPath(GetRigVMGraphFunctionHost().GetObject()).ToString();
		for (const TPair<FGuid, TArray<URigVMCollapseNode*>>& Pair : FunctionsByGuid)
		{
			const TArray<URigVMCollapseNode*>& Aliases = Pair.Value;
			if (Aliases.Num() < 2)
			{
				continue;
			}

			ReGuidedSharedFunctionGuids.AddUnique(Pair.Key);
			bFunctionStoreRebuildPending = true;

			// The build data may hold the copy's header under the shared Guid, which would refuse the keeper at the store rebuild.
			// Only drop an entry this host owns: copies pasted from another asset share that asset's Guid.
			if (URigVMBuildData* BuildData = URigVMBuildData::Get())
			{
				const FRigVMGraphFunctionIdentifier SharedIdentifier(FSoftObjectPath(LiveHostPath), FString(), Pair.Key);
				const FString RegisteredHostPath = BuildData->FindFunctionHeader(SharedIdentifier).LibraryPointer.GetStoredHostPath().ToString();
				if (RegisteredHostPath.Equals(LiveHostPath, ESearchCase::IgnoreCase))
				{
					BuildData->UnregisterPublicFunction(SharedIdentifier);
				}
			}

			// Pasted copies are renamed with a numeric suffix, so an unsuffixed name is the original.
			// If all are suffixed, keep the first; references to the others are re-aimed by name below.
			int32 KeeperIndex = 0;
			for (int32 AliasIndex = 0; AliasIndex < Aliases.Num(); ++AliasIndex)
			{
				if (Aliases[AliasIndex]->GetFName().GetNumber() == NAME_NO_NUMBER_INTERNAL)
				{
					KeeperIndex = AliasIndex;
					break;
				}
			}

			for (int32 AliasIndex = 0; AliasIndex < Aliases.Num(); ++AliasIndex)
			{
				if (AliasIndex == KeeperIndex)
				{
					continue;
				}

				URigVMCollapseNode* Copy = Aliases[AliasIndex];
				const FString Message = FString::Printf(TEXT("Function '%s' shared its identity with '%s'; assigning it a new one."),
					*Copy->GetPathName(), *Aliases[KeeperIndex]->GetPathName());
				// Display under a commandlet (cook): warnings are errors in FN there.
				if (IsRunningCommandlet())
				{
					UE_LOGF(LogRigVMDeveloper, Display, "%ls", *Message);
				}
				else
				{
					UE_LOGF(LogRigVMDeveloper, Warning, "%ls", *Message);
				}

				// Deterministic so every cook of the unsaved asset agrees; the shared Guid keeps it apart from the bootstrap stamp.
				const FString Seed = Copy->GetFunctionIdentifier().GetDeterministicGuidSourceString() + TEXT("|SplitFrom|") + Pair.Key.ToString();
				TMap<FGuid, FGuid> FunctionGuidOldToNew;
				TMap<FGuid, FGuid> ArgumentGuidOldToNew;
				Copy->ReGuidAsDuplicatedFunction(FunctionGuidOldToNew, ArgumentGuidOldToNew, Seed);

				// References still hold the shared Guid, so tell them apart by the name the copy was pasted under.
				for (URigVMGraph* Graph : GetAllModels(true, true))
				{
					for (URigVMNode* Node : Graph->GetNodes())
					{
						URigVMFunctionReferenceNode* ReferenceNode = Cast<URigVMFunctionReferenceNode>(Node);
						if (ReferenceNode == nullptr)
						{
							continue;
						}

						const FRigVMGraphFunctionHeader& ReferenceHeader = ReferenceNode->GetReferencedFunctionHeader();
						if (ReferenceHeader.LibraryPointer.GetGuid() == Pair.Key &&
							ReferenceHeader.Name == Copy->GetFName() &&
							ReferenceHeader.LibraryPointer.GetHostPath().ToString().Equals(LiveHostPath, ESearchCase::IgnoreCase))
						{
							const FRigVMGraphFunctionIdentifier OldIdentifier = ReferenceHeader.LibraryPointer;
							ReferenceNode->RewriteReferencedFunctionGuid(Copy->GetFunctionGuid(), ArgumentGuidOldToNew);
							// Move the registration too, or a keeper update looked up by the shared Guid re-points it at the keeper.
							if (URigVMBuildData* BuildData = URigVMBuildData::Get())
							{
								BuildData->UnregisterFunctionReference(OldIdentifier, ReferenceNode);
								BuildData->RegisterFunctionReference(ReferenceNode->GetReferencedFunctionHeader().LibraryPointer, ReferenceNode);
							}
						}
					}
				}

				// Dirty anyway: the old shared Guid is still on disk until the package is saved.
				Result.bChangedContent = true;
				Result.bRequiresToMarkPackageDirty = true;
			}
		}
#endif
	}
	return Result;
}

#if WITH_EDITOR
FRigVMClientPatchResult FRigVMClient::PatchFunctionReferencesOnLoad()
{
	FRigVMClientPatchResult Result;

	// Mid-remap the data is half-mutated: the host's later patch point re-runs this once the remap is done.
	if (bIsRemappingFunctionIdentifiers)
	{
		return Result;
	}

	// If the asset was copied from one project to another, the function referenced might have a different
	// path, even if the function is internal to the contorl rig. In that case, let's try to find the function
	// in the local function library.

	for (URigVMGraph* Model : *this)
	{
		TArray<URigVMNode*> Nodes = Model->GetNodes();
		for (URigVMLibraryNode* Library : GetFunctionLibrary()->GetFunctions())
		{
			Nodes.Append(Library->GetContainedNodes());
		}

		for (int32 i = 0; i < Nodes.Num(); ++i)
		{
			URigVMNode* Node = Nodes[i];
			if (URigVMFunctionReferenceNode* FunctionReferenceNode = Cast<URigVMFunctionReferenceNode>(Node))
			{
				if (!FunctionReferenceNode->ReferencedNodePtr_DEPRECATED.IsValid())
				{
					(void)FunctionReferenceNode->ReferencedNodePtr_DEPRECATED.LoadSynchronous();
				}
				if (!FunctionReferenceNode->ReferencedNodePtr_DEPRECATED)
				{
					if (FunctionLibrary)
					{
						FString FunctionPath = FunctionReferenceNode->ReferencedNodePtr_DEPRECATED.ToSoftObjectPath().GetSubPathString();

						FString Left, Right;
						if (FunctionPath.Split(TEXT("."), &Left, &Right))
						{
							FString LibraryNodePath = FunctionLibrary->GetNodePath();
							if (Left == FunctionLibrary->GetName())
							{
								if (URigVMLibraryNode* LibraryNode = Cast<URigVMLibraryNode>(FunctionLibrary->FindNode(Right)))
								{
									FunctionReferenceNode->ReferencedNodePtr_DEPRECATED = LibraryNode;
								}
							}
						}
					}
				}

				if (FunctionReferenceNode->ReferencedNodePtr_DEPRECATED.IsValid())
				{
					FunctionReferenceNode->ReferencedFunctionHeader = FunctionReferenceNode->ReferencedNodePtr_DEPRECATED->GetFunctionHeader();
				}
				else if (!FunctionReferenceNode->ReferencedNodePtr_DEPRECATED.IsNull())
				{
					// Deprecated soft-ptr set but no longer resolving (very old asset, function since renamed):
					// recover stored paths from the soft-ptr so the deterministic Guid can still be computed.
					FRigVMGraphFunctionIdentifier& LibraryPointer = FunctionReferenceNode->ReferencedFunctionHeader.LibraryPointer;
					FRigVMGraphFunctionIdentifier::PatchLegacyStoredPathsFromDeprecatedPath(
						LibraryPointer,
						FunctionReferenceNode->ReferencedNodePtr_DEPRECATED.ToSoftObjectPath());
				}

				// Lift the deprecated SoftObjectPath library node into the canonical FString stored path.
				// Guarded on the canonical path being empty so it never clobbers the recovery above.
				FRigVMGraphFunctionIdentifier& LibraryPointer = FunctionReferenceNode->ReferencedFunctionHeader.LibraryPointer;
				if (LibraryPointer.LibraryNode_DEPRECATED.IsValid() && LibraryPointer.LibraryNodePath.IsEmpty())
				{
					FRigVMGraphFunctionIdentifier::SetStoredPaths(
						LibraryPointer,
						LibraryPointer.GetHostPath(),
						LibraryPointer.LibraryNode_DEPRECATED.ToString());
				}

				// Heal a corrupted reference: on move/duplicate the host is redirector-fixed but the FString
				// library-node path is not, so they name different assets. Realign to the host and report for re-save.
				// Display, not Error/Warning: the repair self-heals, so a louder verbosity would fail cook (warnings
				// are errors in FN), automation tests, and commandlets for a condition already fixed in memory.
				FString CorruptNodePath;
				if (LibraryPointer.RepairInconsistentSavedPaths(&CorruptNodePath))
				{
					const FString FuncName = LibraryPointer.GetFunctionFName().ToString();
					const FString HostPath = LibraryPointer.GetHostPath().ToString();
					const FString ContainerAsset = FunctionReferenceNode->GetOutermost()->GetName();
					UE_LOGF(LogRigVMDeveloper, Display, "Repaired corrupted function reference '%ls' in asset '%ls': referenced-function host '%ls' and stored library-node path '%ls' named different assets (asset moved/duplicated without remapping the library-node path).", *FuncName, *ContainerAsset, *HostPath, *CorruptNodePath);
				}

				for (URigVMPin* Pin : FunctionReferenceNode->GetPins())
				{
					if (Pin->IsArray())
					{
						Pin->bIsDynamicArray = true;
					}
				}

				// Seed PinNameToGuid for a reference with no stored argument Guids (pre-GuidForFunctions), reproducing
				// the definition's deterministic argument Guid from the library-node path. Seed off the PRISTINE path
				// (before UpdateFunctionHeaderFromHost overwrites it) so an old-named pin bridges to the renamed argument.
				if (FunctionReferenceNode->PinNameToGuid.IsEmpty() &&
					FunctionReferenceNode->GetLinkerCustomVersion(FRigVMObjectVersion::GUID) < FRigVMObjectVersion::GuidForFunctions)
				{
					const FString StoredLibraryNodePath = LibraryPointer.GetStoredLibraryNodePath();
					if (!StoredLibraryNodePath.IsEmpty())
					{
						for (URigVMPin* Pin : FunctionReferenceNode->GetPins())
						{
							if (Pin->IsRootPin() && !Pin->IsDefinedAsInputVariable())
							{
								FunctionReferenceNode->PinNameToGuid.FindOrAdd(Pin->GetFName()) =
									FGuid::NewDeterministicGuid(StoredLibraryNodePath + TEXT(".") + Pin->GetName());
							}
						}
					}
				}

				// Own references to a Guid split this load were already sorted by the split. The store isn't rebuilt
				// yet and may resolve that Guid to the other function, so a refresh would copy the wrong header.
				const bool bReferencesFunctionSplitThisLoad = bFunctionStoreRebuildPending &&
					ReGuidedSharedFunctionGuids.Contains(LibraryPointer.GetGuid()) &&
					LibraryPointer.GetHostPath() == FSoftObjectPath(GetRigVMGraphFunctionHost().GetObject());

				// Refresh the embedded header from the host's current store so a definition edited while this
				// dependent was unloaded is reflected before recompile. Guarded to a resident host; runs after the seed.
				const FRigVMGraphFunctionData* HostData = bReferencesFunctionSplitThisLoad ? nullptr :
					FunctionReferenceNode->GetReferencedFunctionData(/*bLoadIfNecessary=*/false);
				if (HostData)
				{
					// The host may hold several functions that used to share this Guid; resolve by the stored name
					// before the header refresh below overwrites it with whichever function the Guid found.
					const FRigVMGraphFunctionIdentifier PreRealignIdentifier = LibraryPointer;
					if (FunctionReferenceNode->RealignToNamedFunctionIfAliased())
					{
						if (const FRigVMGraphFunctionData* RealignedData = FunctionReferenceNode->GetReferencedFunctionData(/*bLoadIfNecessary=*/false))
						{
							HostData = RealignedData;
						}
						if (URigVMBuildData* BuildData = URigVMBuildData::Get())
						{
							BuildData->UnregisterFunctionReference(PreRealignIdentifier, FunctionReferenceNode);
							BuildData->RegisterFunctionReference(LibraryPointer, FunctionReferenceNode);
						}

						// Save the heal: if the function is later renamed, a reference still on the shared Guid is lost.
						UE_LOGF(LogRigVMDeveloper, Display, "Function reference '%ls' was re-aimed at the function it names.",
							*FunctionReferenceNode->GetPathName());
						Result.bChangedContent = true;
						Result.bRequiresToMarkPackageDirty = true;
					}

					// A stored host naming a different asset than the resident host means the host was
					// renamed/moved while this dependent was unloaded; the refresh below re-points the header.
					const FString StoredHost = LibraryPointer.GetStoredHostPath().ToString();
					const FString LiveHost = HostData->Header.LibraryPointer.GetStoredHostPath().ToString();
					if (!StoredHost.Equals(LiveHost, ESearchCase::IgnoreCase))
					{
						UE_LOGF(LogRigVMDeveloper, Display, "Function reference '%ls' followed renamed host '%ls' -> '%ls' on load.",
							*FunctionReferenceNode->GetPathName(), *StoredHost, *LiveHost);
					}
					FunctionReferenceNode->UpdateFunctionHeaderFromHost();
				}
			}

			if (URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(Node))
			{
				Nodes.Append(CollapseNode->GetContainedNodes());
			}
		}
	}

	return Result;
}

void FRigVMClient::PatchExternalReferencesToReGuidedFunctions()
{
	// Mid-remap PatchFunctionsOnLoad skipped the store rebuild; keep the list for the host's later re-run.
	if (ReGuidedSharedFunctionGuids.IsEmpty() || bIsRemappingFunctionIdentifiers)
	{
		return;
	}

	if (URigVMBuildData* BuildData = URigVMBuildData::Get())
	{
		const FSoftObjectPath HostPath(GetRigVMGraphFunctionHost().GetObject());
		for (const FGuid& SharedGuid : ReGuidedSharedFunctionGuids)
		{
			const FRigVMGraphFunctionIdentifier SharedIdentifier(HostPath, FString(), SharedGuid);

			// Collect first: realigning moves a reference between the registry's Guid buckets.
			TArray<URigVMFunctionReferenceNode*> References;
			BuildData->ForEachFunctionReference(SharedIdentifier, [&References](URigVMFunctionReferenceNode* Reference)
			{
				References.Add(Reference);
			}, false);

			for (URigVMFunctionReferenceNode* Reference : References)
			{
				const FRigVMGraphFunctionIdentifier OldIdentifier = Reference->GetReferencedFunctionHeader().LibraryPointer;
				if (Reference->RealignToNamedFunctionIfAliased())
				{
					// The store is rebuilt by now, so the header can follow the new Guid as on the in-asset path.
					Reference->UpdateFunctionHeaderFromHost();
					BuildData->UnregisterFunctionReference(OldIdentifier, Reference);
					BuildData->RegisterFunctionReference(Reference->GetReferencedFunctionHeader().LibraryPointer, Reference);

					// Save the heal: if the function is later renamed, a reference still on the shared Guid is lost.
					// SetDirtyFlag, not MarkPackageDirty: the editor ignores the latter while this host is loading.
					// MarkDirtyDuringLoad too: a dependent whose PostLoad loaded this host would reset its flag at the end.
					UE_LOGF(LogRigVMDeveloper, Display, "Function reference '%ls' was re-aimed at the function it names; marking '%ls' dirty.",
						*Reference->GetPathName(), *Reference->GetOutermost()->GetName());
					if (!IsRunningCookCommandlet())
					{
						Reference->GetPackage()->SetDirtyFlag(true);
						if (IRigVMEditorAssetInterface* DependentAsset = Reference->GetImplementingOuter<IRigVMEditorAssetInterface>())
						{
							DependentAsset->MarkDirtyDuringLoad();
						}
					}
				}
			}
		}
	}

	ReGuidedSharedFunctionGuids.Reset();
}

#endif // WITH_EDITOR

int32 FRigVMClient::RemapTraitDefaultValues(TFunctionRef<bool(const UScriptStruct* InTraitStruct, const FString& InValue, FString& OutValue)> InApplyReplacements)
{
	int32 NumRewritten = 0;
	for (URigVMGraph* Graph : GetAllModels(/*bIncludeFunctionLibrary=*/true, /*bRecursive=*/true))
	{
		if (Graph == nullptr)
		{
			continue;
		}

		for (URigVMNode* Node : Graph->GetNodes())
		{
			for (TPair<FString, FRigVMTraitDefaultValueStruct>& TraitDefault : Node->TraitDefaultValues)
			{
				FString NewValue;
				if (InApplyReplacements(Node->GetTraitScriptStruct(FName(*TraitDefault.Key)), TraitDefault.Value.GetValue(), NewValue))
				{
					TraitDefault.Value.SetValue(NewValue);
					++NumRewritten;
				}
			}
		}
	}
	return NumRewritten;
}

int32 FRigVMClient::InvalidateTemplateNodeCaches()
{
	int32 NumInvalidated = 0;
	for (URigVMGraph* Graph : GetAllModels(/*bIncludeFunctionLibrary=*/true, /*bRecursive=*/true))
	{
		if (Graph == nullptr)
		{
			continue;
		}

		for (URigVMNode* Node : Graph->GetNodes())
		{
			// Called through the base pointer: that is where this struct has access, and the template override is virtual.
			if (Node != nullptr && Node->IsA<URigVMTemplateNode>())
			{
				Node->InvalidateCache();
				++NumInvalidated;
			}
		}
	}
	return NumInvalidated;
}

int32 FRigVMClient::RefreshLocalFunctionReferencePins()
{
	if (FunctionLibrary == nullptr)
	{
		return 0;
	}

	URigVMController* LibraryController = GetOrCreateController(FunctionLibrary);
	if (LibraryController == nullptr)
	{
		return 0;
	}

	int32 NumRefreshed = 0;
	for (URigVMLibraryNode* Function : FunctionLibrary->GetFunctions())
	{
		if (Function != nullptr)
		{
			LibraryController->RefreshFunctionReferences(Function, /*bSetupUndoRedo=*/false, /*bLoadIfNecessary=*/false, /*bSetupOrphanPins=*/false);
			++NumRefreshed;
		}
	}
	return NumRefreshed;
}

int32 FRigVMClient::RepairFunctionReferenceHostsAfterDuplication(const TMap<FSoftObjectPath, FSoftObjectPath>& Redirects)
{
	int32 NumRepaired = 0;

	const TArray<URigVMGraph*> AllModels = GetAllModels(/*bIncludeFunctionLibrary=*/true, /*bRecursive=*/true);
	RigVMPathUtils::ForEachFunctionReferenceNode(AllModels, [&Redirects, &NumRepaired](URigVMFunctionReferenceNode& ReferenceNode)
	{
		bool bRepaired = false;

		// Legacy assets still populate the deprecated soft-ptr, and PatchFunctionReferencesOnLoad can rebuild the header from it.
		const FSoftObjectPath DeprecatedPath = ReferenceNode.ReferencedNodePtr_DEPRECATED.ToSoftObjectPath();
		if (!DeprecatedPath.IsNull())
		{
			const FSoftObjectPath DeprecatedAsset = DeprecatedPath.GetWithoutSubPath();
			if (const FSoftObjectPath* NewDeprecatedAsset = Redirects.Find(DeprecatedAsset))
			{
				ReferenceNode.ReferencedNodePtr_DEPRECATED = TSoftObjectPtr<URigVMLibraryNode>(
					FSoftObjectPath(NewDeprecatedAsset->GetAssetPath(), DeprecatedPath.GetSubPathString()));
				bRepaired = true;
			}
		}

		FRigVMGraphFunctionIdentifier& LibraryPointer = ReferenceNode.ReferencedFunctionHeader.LibraryPointer;
		const FSoftObjectPath HostAsset = LibraryPointer.GetHostPath().GetWithoutSubPath();
		if (const FSoftObjectPath* NewAsset = Redirects.Find(HostAsset))
		{
			// The relocation RemapFunctionIdentifiers applies, with the library path spelled the way OnAdvancedCopyComplete spells it.
			const FString OldHostPath = HostAsset.ToString();
			const FString NewHostPath = NewAsset->ToString();
			RelocateFunctionIdentifierPaths(LibraryPointer, OldHostPath, NewHostPath,
				OldHostPath + TEXT(":RigVMFunctionLibrary"), NewHostPath + TEXT(":RigVMFunctionLibrary"));
			bRepaired = true;
		}

		if (bRepaired)
		{
			// Path repair alone does not stick: header resolution is Guid-first and the SOURCE still answers for the old Guid, so adopt the
			// copied function's whole identity (paths and Guid) from the new host's store, by name. Resolve that host from the repaired
			// stored path, not via ResolveHost(): its Guid-first hook would answer with the source and copy the source identity back.
			if (IRigVMGraphFunctionHost* NewHost = Cast<IRigVMGraphFunctionHost>(LibraryPointer.GetStoredHostPath().ResolveObject()))
			{
				FRigVMGraphFunctionStore* NewStore = NewHost->GetRigVMGraphFunctionStore();
				const FRigVMGraphFunctionData* NewData = NewStore
					? NewStore->FindFunctionByName(LibraryPointer.GetFunctionFName())
					: nullptr;
				if (NewData != nullptr)
				{
					// Move the registration with the identity, or the reference index stays keyed by the source's Guid.
					const FRigVMGraphFunctionIdentifier OldIdentifier = ReferenceNode.ReferencedFunctionHeader.LibraryPointer;
					ReferenceNode.ReferencedFunctionHeader.LibraryPointer = NewData->Header.LibraryPointer;
					if (URigVMBuildData* BuildData = URigVMBuildData::Get())
					{
						BuildData->UnregisterFunctionReference(OldIdentifier, &ReferenceNode);
						BuildData->RegisterFunctionReference(NewData->Header.LibraryPointer, &ReferenceNode);
					}
				}
			}

			// Pull the header data (arguments, types, variant) from the store the reference now names.
			ReferenceNode.UpdateFunctionHeaderFromHost();
			++NumRepaired;
		}
	});

	return NumRepaired;
}

void FRigVMClient::PatchFunctionsOnLoad(IRigVMGraphFunctionHost* FunctionHost, TArray<FName>& BackwardsCompatiblePublicFunctions, TMap<URigVMLibraryNode*, FRigVMGraphFunctionHeader>& OldHeaders)
{
	// Mid-remap headers are half-mutated; the host's later patch point re-runs this.
	if (bIsRemappingFunctionIdentifiers)
	{
		return;
	}
	if (!FunctionHost)
	{
		return;
	}
	
	if (FRigVMGraphFunctionStore* Store = FunctionHost->GetRigVMGraphFunctionStore())
	{
		// Lets rebuild the FunctionStore from the model
		if (FunctionLibrary)
		{
			Store->PublicFunctions.Reset();
			Store->PrivateFunctions.Reset();

			for (URigVMLibraryNode* LibraryNode : FunctionLibrary->GetFunctions())
			{
				// Fix array pins to be marked as dynamic array
				for (URigVMPin* Pin : LibraryNode->GetPins())
				{
					if (Pin->IsArray())
					{
						Pin->bIsDynamicArray = true;
					}
				}
				if (URigVMFunctionEntryNode* EntryNode = LibraryNode->GetEntryNode())
				{
					for (URigVMPin* Pin : EntryNode->GetPins())
					{
						if (Pin->IsArray())
						{
							Pin->bIsDynamicArray = true;
						}
					}
				}
				if (URigVMFunctionReturnNode* ReturnNode = LibraryNode->GetReturnNode())
				{
					for (URigVMPin* Pin : ReturnNode->GetPins())
					{
						if (Pin->IsArray())
						{
							Pin->bIsDynamicArray = true;
						}
					}
				}

				bool bIsPublic = FunctionLibrary->IsFunctionPublic(LibraryNode->GetFName());
				if (!bIsPublic)
				{
					bIsPublic = BackwardsCompatiblePublicFunctions.Contains(LibraryNode->GetFName());
					if (bIsPublic)
					{
						FunctionLibrary->PublicFunctionNames.Add(LibraryNode->GetFName());
					}
				}

				FRigVMGraphFunctionHeader Header = LibraryNode->GetFunctionHeader(FunctionHost);
				if (FRigVMGraphFunctionHeader* OldHeader = OldHeaders.Find(LibraryNode))
				{
					Header.ExternalVariables = OldHeader->ExternalVariables;
					Header.Dependencies = OldHeader->Dependencies;
					Header.Layout = OldHeader->Layout;
				}

				const FRigVMVariant* Variant = FunctionLibrary->GetFunctionVariant(LibraryNode->GetFName());
				if (!Variant)
				{
					Header.Variant.Guid = FRigVMVariant::GenerateGUID(Header.LibraryPointer.GetLibraryNodePathString());
					FunctionLibrary->FunctionToVariant.FindOrAdd(Header.Name) = Header.Variant;
				}
				else
				{
					Header.Variant = *Variant;
				}

				if (FRigVMGraphFunctionData* FunctionData = Store->AddFunction(Header, bIsPublic))
				{
					if (bIsPublic)
					{
						// The rebuilt header carries the authoritative live paths for this Guid: (re)assert the
						// BuildData registration so fresh duplicates register at their first store rebuild and
						// renamed hosts refresh stale entries. Transient hosts (PIE/reinstance) stay out.
						const FString HostPathString = Header.LibraryPointer.GetStoredHostPath().ToString();
						if (!HostPathString.StartsWith(TEXT("/Engine/Transient")) && !HostPathString.StartsWith(TEXT("/Temp/")))
						{
							URigVMBuildData::Get()->RegisterPublicFunction(Header.LibraryPointer, Header);
						}
						UpdateGraphFunctionSerializedGraph(LibraryNode);
					}
					else
					{
						FunctionData->SerializedCollapsedNode_DEPRECATED.Empty();
						FunctionData->CollapseNodeArchive.Empty();
					}
				}
			}

			// Update dependencies and external variables if needed
			for (URigVMLibraryNode* LibraryNode : FunctionLibrary->GetFunctions())
			{
				UpdateExternalVariablesForFunction(LibraryNode);
				UpdateDependenciesForFunction(LibraryNode);
			}
			bFunctionStoreRebuildPending = false;
		}
	}
}

FRigVMClientPatchResult FRigVMClient::PatchPinDefaultValues()
{
	FRigVMClientPatchResult Result;
	
	TArray<URigVMGraph*> AllModels = GetAllModelsLeavesFirst(true);
	TGuardValue<bool> ClientIgnoreModificationsGuard(bIgnoreModelNotifications, true);
	for(URigVMGraph* Model : AllModels)
	{
		URigVMController* Controller = GetOrCreateController(Model);
		TGuardValue<bool> GuardIsTransacting(Controller->bIsTransacting, true);
		Result.Merge(Controller->PatchPinDefaultValues());
	}

	return Result;
}

void FRigVMClient::ProcessDetachedLinks()
{
	TArray<URigVMGraph*> AllModels = GetAllModels(true, true);
	for(URigVMGraph* Model : AllModels)
	{
		URigVMController* Controller = GetOrCreateController(Model);
		Controller->ProcessDetachedLinks();
	}
}

void FRigVMClient::PreSave(FObjectPreSaveContext ObjectSaveContext)
{
	if (!ObjectSaveContext.IsCooking())
	{
		if (IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(GetOuter()))
		{
			if (TScriptInterface<IRigVMGraphFunctionHost> FunctionHost = ClientHost->GetRigVMGraphFunctionHost())
			{
				if (FRigVMGraphFunctionStore* Store = FunctionHost->GetRigVMGraphFunctionStore())
				{
					for (URigVMNode* Node : FunctionLibrary->GetNodes())
					{
						if (URigVMLibraryNode* LibraryNode = Cast<URigVMLibraryNode>(Node))
						{
							FRigVMGraphFunctionIdentifier Identifier = LibraryNode->GetFunctionIdentifier();
							if (Store->IsFunctionPublic(Identifier))
							{
								UpdateGraphFunctionSerializedGraph(LibraryNode);
							}
						}
					}

					// Realign any reference whose address drifted in-session before it's written, so corruption isn't persisted.
					for (URigVMGraph* Model : *this)
					{
						TArray<URigVMNode*> AllNodes = Model->GetNodes();
						for (URigVMLibraryNode* Library : FunctionLibrary->GetFunctions())
						{
							AllNodes.Append(Library->GetContainedNodes());
						}
						for (int32 NodeIndex = 0; NodeIndex < AllNodes.Num(); ++NodeIndex)
						{
							if (URigVMFunctionReferenceNode* RefNode = Cast<URigVMFunctionReferenceNode>(AllNodes[NodeIndex]))
							{
								FRigVMGraphFunctionIdentifier& RefPointer = RefNode->ReferencedFunctionHeader.LibraryPointer;
								FString CorruptNodePath;
								if (RefPointer.RepairInconsistentSavedPaths(&CorruptNodePath))
								{
									UE_LOGF(LogRigVMDeveloper, Display, "Repaired corrupted function reference '%ls' in asset '%ls' on save: referenced-function host '%ls' and stored library-node path '%ls' named different assets. Persisting the fix.", *RefPointer.GetFunctionFName().ToString(), *RefNode->GetOutermost()->GetName(), *RefPointer.GetHostPath().ToString(), *CorruptNodePath);
								}
							}
							if (URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(AllNodes[NodeIndex]))
							{
								AllNodes.Append(CollapseNode->GetContainedNodes());
							}
						}
					}

					// And the function definitions held in this host's store.
					Store->RepairInconsistentSavedPaths();
				}
			}
		}
	}
}

void FRigVMClient::HandleGraphModifiedEvent(ERigVMGraphNotifType InNotifType, URigVMGraph* InGraph, UObject* InSubject)
{
	if (bIgnoreModelNotifications)
	{
		return;
	}
	
#if WITH_EDITOR

	IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(GetOuter());
	TScriptInterface<IRigVMGraphFunctionHost> FunctionHost = nullptr;
	FRigVMGraphFunctionStore* FunctionStore = nullptr;
	if (ClientHost)
	{
		FunctionHost = ClientHost->GetRigVMGraphFunctionHost();
		if (FunctionHost)
		{
			FunctionStore = FunctionHost->GetRigVMGraphFunctionStore();
		}
	}

	switch (InNotifType)
	{
		case ERigVMGraphNotifType::NodeAdded: // A node has been added to the graph (Subject == URigVMNode)
		{
			// A node was added directly into the function library
			if(URigVMFunctionLibrary* Library = Cast<URigVMFunctionLibrary>(InGraph))
			{
				if (URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(InSubject))
				{
					if (GetOuter()->Implements<URigVMClientHost>())
					{
						if (FunctionStore && FunctionHost)
						{
							FRigVMGraphFunctionHeader Header = CollapseNode->GetFunctionHeader(FunctionHost.GetInterface());

							if (!Library->GetFunctionVariant(Header.Name))
							{
								Header.Variant.Guid = FRigVMVariant::GenerateGUID();
								Library->FunctionToVariant.Add(Header.Name, Header.Variant);
							}

							FunctionStore->AddFunction(Header, false);
						}
					}
				}
			}
			// A node was added into the contained graph of a function
			else if(URigVMLibraryNode* LibraryNode = Cast<URigVMNode>(InSubject)->FindFunctionForNode())
			{
				DirtyGraphFunctionCompilationData(LibraryNode);
				if (URigVMFunctionReferenceNode* FunctionReference = Cast<URigVMFunctionReferenceNode>(InSubject))
				{
					UpdateDependenciesForFunction(LibraryNode);
					UpdateExternalVariablesForFunction(LibraryNode);
				}
			}
			break;	
		}
		case ERigVMGraphNotifType::NodeRemoved: // A node has been removed from the graph (Subject == URigVMNode)
		{		
			if (URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(InSubject))
			{
				if(CollapseNode->IsGraphFunctionDefinition())
				{
					if (GetOuter()->Implements<URigVMClientHost>())
					{
						if (FunctionStore && FunctionHost)
						{
							FunctionStore->RemoveFunction(FRigVMGraphFunctionIdentifier (FunctionHost.GetObject(), CollapseNode->GetPathName()));
						}
					}
				}
			}
			// A node was removed from the contained graph of a function
			else if(URigVMLibraryNode* LibraryNode = Cast<URigVMNode>(InSubject)->FindFunctionForNode())
			{
				DirtyGraphFunctionCompilationData(LibraryNode);
				if (URigVMFunctionReferenceNode* FunctionReference = Cast<URigVMFunctionReferenceNode>(InSubject))
				{
					UpdateDependenciesForFunction(LibraryNode);
					UpdateExternalVariablesForFunction(LibraryNode);
				}
			}
			break;	
		}
		case ERigVMGraphNotifType::LocalVariableAdded:
		case ERigVMGraphNotifType::LocalVariableRemoved:
		case ERigVMGraphNotifType::LocalVariableDefaultValueChanged:
		case ERigVMGraphNotifType::LocalVariableRenamed:
		case ERigVMGraphNotifType::LocalVariableTypeChanged:
		{
			if(URigVMLibraryNode* LibraryNode = Cast<URigVMLibraryNode>(InSubject))
			{
				DirtyGraphFunctionCompilationData(LibraryNode);
			}
			break;
		}
		case ERigVMGraphNotifType::VariableAdded: // A variable has been added (Subject == URigVMVariableNode)
		case ERigVMGraphNotifType::VariableRemoved: // A variable has been removed (Subject == URigVMVariableNode)
		case ERigVMGraphNotifType::VariableRenamed: // A variable has been renamed (Subject == URigVMVariableNode)
		{
			if(URigVMLibraryNode* LibraryNode = Cast<URigVMNode>(InSubject)->FindFunctionForNode())
			{
				DirtyGraphFunctionCompilationData(LibraryNode);
				UpdateExternalVariablesForFunction(LibraryNode);
			}
			break;
		}
		case ERigVMGraphNotifType::FunctionRenamed: // A node has been renamed in the graph (Subject == URigVMNode)
		{
			if (URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(InSubject))
			{
				if (CollapseNode->IsGraphFunctionDefinition())
				{
					if (IRigVMGraphFunctionHost* Host = CollapseNode->GetFunctionIdentifier().ResolveHost(false))
					{
						// Identity Guid is stable across rename, so look up by identifier, not previous name.
						if (FRigVMGraphFunctionData* Data = Host->GetRigVMGraphFunctionStore()->FindFunction(CollapseNode->GetFunctionIdentifier()))
						{
							const FRigVMVariant Variant = Data->Header.Variant;
							Data->Header = CollapseNode->GetFunctionHeader();
							Data->Header.Variant = Variant;

							// References are keyed by identity Guid (unchanged on rename), so no re-keying. Refresh loaded
							// references' display header; unloaded ones self-heal on load, so don't force-load them.
							UpdateFunctionReferences(Data->Header, true, false);
							UpdateGraphFunctionData(CollapseNode);
						}
					}
				}
			}
			break;
		}
		case ERigVMGraphNotifType::NodeColorChanged: // A node's color has changed (Subject == URigVMNode)
		case ERigVMGraphNotifType::NodeCategoryChanged: // A node's category has changed (Subject == URigVMNode)
		case ERigVMGraphNotifType::NodeKeywordsChanged: // A node's keywords have changed (Subject == URigVMNode)
		case ERigVMGraphNotifType::NodeDescriptionChanged: // A node's description has changed (Subject == URigVMNode)
		case ERigVMGraphNotifType::NodeTitleChanged: // A node's title has changed (Subject == URigVMNode)
		case ERigVMGraphNotifType::VariantTagsChanged: // The tags in the header of this function variant have changed (Subject == URigVMLibraryNode)
		{
			if (URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(InSubject))
			{
				if(CollapseNode->IsGraphFunctionDefinition())
				{
					UpdateGraphFunctionData(CollapseNode);
				}
			}
			break;
		}
		
		case ERigVMGraphNotifType::PinAdded: // A pin has been added to a given node (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinRemoved: // A pin has been removed from a given node (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinRenamed: // A pin has been renamed (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinArraySizeChanged: // An array pin's size has changed (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinDefaultValueChanged: // A pin's default value has changed (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinDirectionChanged: // A pin's direction has changed (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinTypeChanged: // A pin's data type has changed (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinIndexChanged: // A pin's index has changed (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinWatchedChanged: // A pin's watch state has changed (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinDisplayNameChanged: // A pin's display name / UI label has changed (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinCategoryChanged: // A pin's category has changed (Subject == URigVMPin)
		case ERigVMGraphNotifType::PinCategoryExpansionChanged: // A pin category has been collapsed / expanded on the function node (Subject == URigVMNode)
		case ERigVMGraphNotifType::FunctionVariantGuidChanged: // A function has changed its guid (Subject == URigVMLibraryNode)
		{
			URigVMNode* Node = Cast<URigVMNode>(InSubject);
			if (const URigVMPin* Pin = Cast<URigVMPin>(InSubject))
			{
				Node = Cast<URigVMNode>(Pin->GetNode());
			}
			if(Node)
			{
				if (URigVMLibraryNode* LibraryNode = Node->FindFunctionForNode())
				{
					DirtyGraphFunctionCompilationData(LibraryNode);
				}
				if (const URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(Node))
				{
					if(CollapseNode->IsGraphFunctionDefinition())
					{
						UpdateGraphFunctionData(CollapseNode);
						UpdateExternalVariablesForFunction(CollapseNode);
					}
				}
			}
			break;
		}
		case ERigVMGraphNotifType::PinCategoriesChanged: // A node's category list has changed (Subject == URigVMNode)
		{
			if (const URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(InSubject))
			{
				if(CollapseNode->IsGraphFunctionDefinition())
				{
					UpdateGraphFunctionData(CollapseNode);
				}
			}
			break;
		}
		case ERigVMGraphNotifType::LinkAdded: // A link has been added (Subject == URigVMLink)
		case ERigVMGraphNotifType::LinkRemoved: // A link has been removed (Subject == URigVMLink)
		{
			if (URigVMLink* Link = Cast<URigVMLink>(InSubject))
			{
				if (URigVMNode* OuterNode = Cast<URigVMNode>(Link->GetGraph()->GetOuter()))
				{
					if (URigVMLibraryNode* LibraryNode = OuterNode->FindFunctionForNode())
					{
						DirtyGraphFunctionCompilationData(LibraryNode);
					}
				}
			}

			break;
		}

		case ERigVMGraphNotifType::FunctionAccessChanged: // A function was made public/private
		{
			if (URigVMLibraryNode* LibraryNode = Cast<URigVMLibraryNode>(InSubject))
			{
				if (URigVMFunctionLibrary* Library = Cast<URigVMFunctionLibrary>(InGraph))
				{
					bool bIsPublic = Library->IsFunctionPublic(LibraryNode->GetFName());
					if (FRigVMGraphFunctionStore* Store = FindFunctionStore(LibraryNode))
					{
						const FRigVMGraphFunctionIdentifier Id = LibraryNode->GetFunctionIdentifier();
						Store->MarkFunctionAsPublic(Id, bIsPublic);
						if(bIsPublic)
						{
							URigVMBuildData::Get()->RegisterPublicFunction(Id, Store->FindFunction(Id)->Header);
							UpdateGraphFunctionSerializedGraph(LibraryNode);
						}
						else
						{
							URigVMBuildData::Get()->UnregisterPublicFunction(Id);
						}
					}
				}
			}
			break;
		}
		
		default:
		{
			break;
		}
	}

	PostGraphModifiedDelegate.Broadcast(InNotifType, InGraph, InSubject);
#endif
}

FRigVMGraphFunctionStore* FRigVMClient::FindFunctionStore(const URigVMLibraryNode* InLibraryNode)
{
	if (IRigVMClientHost* ClientHost = InLibraryNode->GetImplementingOuter<IRigVMClientHost>())
	{
		if (TScriptInterface<IRigVMGraphFunctionHost> FunctionHost = ClientHost->GetRigVMGraphFunctionHost())
		{
			return FunctionHost->GetRigVMGraphFunctionStore();
		}
	}
	return nullptr;
}

bool FRigVMClient::UpdateFunctionReferences(const FRigVMGraphFunctionHeader& Header, bool bUpdateDependencies, bool bUpdateExternalVariables)
{
	// Never push half-mutated headers to registered references mid-remap.
	if (bIsRemappingFunctionIdentifiers)
	{
		return false;
	}

	URigVMBuildData* BuildData = URigVMBuildData::Get();
	if (const FRigVMFunctionReferenceArray* FunctionReferenceArray = BuildData->FindFunctionReferences(Header.LibraryPointer))
	{
		// A fresh duplicate transiently shares the source's Guids, so refresh only same-host references.
		// Compare stored paths, not GetHostPath(): the Guid hook resolves both sides to the same
		// registered entry. Transient hosts are exempt: mid-reinstance the paths legitimately diverge.
		const FString IncomingHostPath = Header.LibraryPointer.GetStoredHostPath().ToString();
		for (int32 i=0; i<FunctionReferenceArray->Num(); ++i)
		{
			const TSoftObjectPtr<URigVMFunctionReferenceNode>& Reference = FunctionReferenceArray->FunctionReferences[i];

			// Only update references that are loaded
			// Other references will be updated when they are loaded
			if (Reference.IsValid())
			{
				URigVMFunctionReferenceNode* Node = Reference.Get();

				const FString ReferencedHostPath = Node->ReferencedFunctionHeader.LibraryPointer.GetStoredHostPath().ToString();
				const bool bHostsComparable = !IncomingHostPath.IsEmpty() && !ReferencedHostPath.IsEmpty()
					&& !IncomingHostPath.Contains(TEXT("/Engine/Transient")) && !ReferencedHostPath.Contains(TEXT("/Engine/Transient"));
				if (bHostsComparable && !IncomingHostPath.Equals(ReferencedHostPath, ESearchCase::IgnoreCase))
				{
					// The Guid owns the authoritative paths (the incoming header). A stored host that no
					// longer resolves - or resolves via redirector to the incoming host - is the same host
					// pre-rename, so adopt it. Only a stored host still naming a DIFFERENT live object is a
					// real alias (a fresh duplicate transiently sharing this Guid) and is left alone.
					UObject* ReferencedHostObject = FSoftObjectPath(ReferencedHostPath).ResolveObject();
					if (ReferencedHostObject != nullptr && ReferencedHostObject != FSoftObjectPath(IncomingHostPath).ResolveObject())
					{
						continue;
					}
				}

				Node->Modify();
				Node->ReferencedFunctionHeader = Header;
				Node->InvalidateCache();

				if (bUpdateDependencies || bUpdateExternalVariables)
				{
					if (URigVMLibraryNode* LibraryNode = Node->FindFunctionForNode())
					{
						IRigVMClientHost* OtherClientHost = LibraryNode->GetImplementingOuter<IRigVMClientHost>();
						if (bUpdateDependencies)
						{
							OtherClientHost->GetRigVMClient()->UpdateDependenciesForFunction(LibraryNode);
						}
						if (bUpdateExternalVariables)
						{								
							OtherClientHost->GetRigVMClient()->UpdateExternalVariablesForFunction(LibraryNode);
						}
					}
				}
				Node->MarkPackageDirty();
			}
		}
	}
	return true;
}

bool FRigVMClient::UpdateGraphFunctionData(const URigVMLibraryNode* InLibraryNode)
{
	if (IRigVMClientHost* ClientHost = InLibraryNode->GetImplementingOuter<IRigVMClientHost>())
	{
		if (TScriptInterface<IRigVMGraphFunctionHost> FunctionHost = ClientHost->GetRigVMGraphFunctionHost())
		{
			if (FRigVMGraphFunctionStore* Store = FindFunctionStore(InLibraryNode))
			{
				if (FRigVMGraphFunctionData* Data = Store->UpdateFunctionInterface(InLibraryNode->GetFunctionHeader(FunctionHost.GetInterface())))
				{
					if (Store->IsFunctionPublic(Data->Header.LibraryPointer))
					{
						URigVMBuildData::Get()->UpdatePublicFunctionHeader(Data->Header.LibraryPointer, Data->Header);
					}
					UpdateFunctionReferences(Data->Header, false, false);
					return true;
				}
			}
		}
	}	
	
	return false;	
}

bool FRigVMClient::UpdateExternalVariablesForFunction(const URigVMLibraryNode* InLibraryNode)
{
	if (FRigVMGraphFunctionStore* Store = FindFunctionStore(InLibraryNode))
	{
		FRigVMGraphFunctionIdentifier Identifier = InLibraryNode->GetFunctionIdentifier();
		if (Store->UpdateExternalVariables(Identifier, InLibraryNode->GetExternalVariables()))
		{
			bool bPublic;
			const FRigVMGraphFunctionData* Data = Store->FindFunction(Identifier, &bPublic);
			
			if (bPublic)
			{
				URigVMBuildData::Get()->UpdatePublicFunctionHeader(Identifier, Data->Header);
			}
			
			UpdateFunctionReferences(Data->Header, false, true);
			return true;
		}
	}
	
	return false;
}

bool FRigVMClient::UpdateDependenciesForFunction(const URigVMLibraryNode* InLibraryNode)
{
	if (FRigVMGraphFunctionStore* Store = FindFunctionStore(InLibraryNode))
	{
		TMap<FRigVMGraphFunctionIdentifier, uint32> Dependencies = InLibraryNode->GetDependencies();
		FRigVMGraphFunctionIdentifier Identifier = InLibraryNode->GetFunctionIdentifier();
		if (Store->UpdateDependencies(Identifier, Dependencies))
		{
			bool bPublic;
			const FRigVMGraphFunctionData* Data = Store->FindFunction(Identifier, &bPublic);
			
			if (bPublic)
			{
				URigVMBuildData::Get()->UpdatePublicFunctionHeader(Identifier, Data->Header);
			}
			
			UpdateFunctionReferences(Data->Header, true, false);
			return true;
		}
	}
	
	return false;
}

bool FRigVMClient::DirtyGraphFunctionCompilationData(URigVMLibraryNode* InLibraryNode)
{
	if (FRigVMGraphFunctionStore* Store = FindFunctionStore(InLibraryNode))
	{
		FRigVMGraphFunctionIdentifier Identifier = InLibraryNode->GetFunctionIdentifier();
		if (const FRigVMGraphFunctionData* Data = Store->FindFunction(Identifier))
		{
			Store->RemoveFunctionCompilationData(Identifier);

			// References to this function will check if the compilation hash matches, and will recompile if they
			// see a different compilation hash. No need to dirty their compilation data.
			
			return true;
		}
	}

	return false;
}

bool FRigVMClient::UpdateGraphFunctionSerializedGraph(URigVMLibraryNode* InLibraryNode)
{
	if (FRigVMGraphFunctionStore* Store = FindFunctionStore(InLibraryNode))
	{
		const FRigVMGraphFunctionIdentifier Identifier = InLibraryNode->GetFunctionIdentifier();
		if (FRigVMGraphFunctionData* Data = Store->FindFunction(Identifier))
		{
			Data->SerializedCollapsedNode_DEPRECATED.Empty();

			URigVMController* Controller = GetOrCreateController(InLibraryNode->GetGraph());
			check(Controller);
			Data->CollapseNodeArchive.Reset();
			(void)Controller->ExportFunctionToArchive(Identifier.GetFunctionFName(), Data->CollapseNodeArchive);

			return true;
		}
	}
	return false;
}

bool FRigVMClient::IsFunctionPublic(URigVMLibraryNode* InLibraryNode)
{
	if (FRigVMGraphFunctionStore* Store = FindFunctionStore(InLibraryNode))
	{
		return Store->IsFunctionPublic(InLibraryNode->GetFunctionIdentifier());
	}
	return false;
}

#if WITH_EDITOR

bool FRigVMClient::UpgradeAllOccurencesOfNodes(const TArray<URigVMNode*>& InNodesToUpgrade, UObject* InOuter, bool bSetupUndoRedo)
{
	TArray<UScriptStruct*> ScriptStructsToFind;
	for(const URigVMNode* NodeToUpgrade : InNodesToUpgrade)
	{
		if(!NodeToUpgrade || !IsValid(NodeToUpgrade))
		{
			return false;
		}
		
		if(!NodeToUpgrade->CanBeUpgraded())
		{
			continue;
		}
		
		if(const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(NodeToUpgrade))
		{
			ScriptStructsToFind.AddUnique(UnitNode->GetScriptStruct());
		}
		else if(const URigVMDispatchNode* DispatchNode = Cast<URigVMDispatchNode>(NodeToUpgrade))
		{
			if(const FRigVMDispatchFactory* Factory = DispatchNode->GetFactory())
			{
				ScriptStructsToFind.AddUnique(Factory->GetScriptStruct());
			}
		}
	}

	if(ScriptStructsToFind.IsEmpty())
	{
		return false;
	}

	TArray<URigVMGraph*> AllGraphs = GetAllModelsLeavesFirst(true);
	TArray<TArray<URigVMNode*>> NodesPerGraph;
	NodesPerGraph.AddDefaulted(AllGraphs.Num());

	for(int32 GraphIndex = 0; GraphIndex < AllGraphs.Num(); GraphIndex++)
	{
		const URigVMGraph* Graph = AllGraphs[GraphIndex];
		
		for(URigVMNode* Node : Graph->GetNodes())
		{
			if(const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node))
			{
				if(ScriptStructsToFind.Contains(UnitNode->GetScriptStruct()))
				{
					NodesPerGraph[GraphIndex].Add(Node);
				}
			}
			else if(const URigVMDispatchNode* DispatchNode = Cast<URigVMDispatchNode>(Node))
			{
				if(const FRigVMDispatchFactory* Factory = DispatchNode->GetFactory())
				{
					if(ScriptStructsToFind.Contains(Factory->GetScriptStruct()))
					{
						NodesPerGraph[GraphIndex].Add(Node);
					}
				}
			}
		}
	}

	TSharedPtr<FScopedTransaction> Transaction;
	if(bSetupUndoRedo)
	{
		Transaction = MakeShared<FScopedTransaction>(NSLOCTEXT("RigVMClient", "UpgradeAllOccurencesOfNodes", "Upgrade Nodes"));
		InOuter->Modify();
	}
	
	FScopedSlowTask UpgradeNodesSlowTask((float)NodesPerGraph.Num(), NSLOCTEXT("RigVMClient", "UpgradeAllOccurencesOfNodes", "Upgrade Nodes"));
	UpgradeNodesSlowTask.MakeDialog(true);

	bool bResult = true;
	for(int32 GraphIndex = 0; GraphIndex < AllGraphs.Num(); GraphIndex++)
	{
		UpgradeNodesSlowTask.EnterProgressFrame(1.0f, FText::FromString(FString::Printf(TEXT("Processing nodes of graph '%s'"), *AllGraphs[GraphIndex]->GetGraphName())));
		UpgradeNodesSlowTask.ForceRefresh();
		
		if(NodesPerGraph[GraphIndex].IsEmpty())
		{
			continue;
		}
		URigVMController* Controller = GetOrCreateController((AllGraphs[GraphIndex]));
		const TArray<URigVMNode*> UpgradedNodes = Controller->UpgradeNodes(NodesPerGraph[GraphIndex], true, bSetupUndoRedo);
		if(UpgradedNodes.Num() != NodesPerGraph[GraphIndex].Num())
		{
			bResult = false;
		}
	}

	return bResult;
}

#endif