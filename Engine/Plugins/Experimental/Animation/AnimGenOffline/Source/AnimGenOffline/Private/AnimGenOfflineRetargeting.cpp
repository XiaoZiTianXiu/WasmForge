// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineRetargeting.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "AnimGenOfflineRetargetPose.h"

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRetargetBoneDirectionOp.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Set.h"
#include "ContentBrowserModule.h"
#include "Engine/SkeletalMesh.h"
#include "IAssetTools.h"
#include "IContentBrowserSingleton.h"
#include "ISequencer.h"
#include "Modules/ModuleManager.h"
#include "ReferenceSkeleton.h"
#include "Retargeter/IKRetargetChainMapping.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetOps.h"
#include "StructUtils/InstancedStruct.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/IKRetargetProfile.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "Retargeter/RetargetOps/PelvisMotionOp.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Retargeter/RetargetOps/RootMotionGeneratorOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigAutoCharacterizer.h"
#include "RigEditor/IKRigAutoFBIK.h"
#include "RigEditor/IKRigController.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineRetargeting"

namespace UE::AnimGenOffline
{
	bool DoTargetPosesMatchCharacter(const FAnimGenOfflineTargetPoseData& Data, const USkeletalMesh& CharacterMesh)
	{
		const FReferenceSkeleton& RefSkeleton = CharacterMesh.GetRefSkeleton();
		if (Data.BoneNames.Num() != RefSkeleton.GetNum())
		{
			return false;
		}
		for (int32 BoneIndex = 0; BoneIndex < Data.BoneNames.Num(); ++BoneIndex)
		{
			if (Data.BoneNames[BoneIndex] != RefSkeleton.GetBoneName(BoneIndex))
			{
				return false;
			}
		}
		return true;
	}

	namespace
	{
		/**
		 * A chain's bones, walked from its end bone up to its start bone. A chain is a single branch, so that
		 * walk visits exactly its bones without needing the child lists. Returns false when the walk never
		 * reaches the start bone, which covers a skeleton missing either bone and a loose match whose two
		 * bones do not share a branch. A false result leaves OutBoneNames empty, because the partial walk
		 * runs all the way to the root and every one of its ancestors would be a wrong answer.
		 * OutBoneNames is reused across calls so a per-chain loop allocates once.
		 */
		bool TryCollectChainBones(const FIKRigSkeleton& Skeleton, FName StartBoneName, FName EndBoneName,
		                          TArray<FName>& OutBoneNames)
		{
			OutBoneNames.Reset();

			const int32 StartIndex = Skeleton.GetBoneIndexFromName(StartBoneName);
			int32 BoneIndex = Skeleton.GetBoneIndexFromName(EndBoneName);
			while (BoneIndex != INDEX_NONE)
			{
				OutBoneNames.Add(Skeleton.GetBoneNameFromIndex(BoneIndex));
				if (BoneIndex == StartIndex)
				{
					return true;
				}
				BoneIndex = Skeleton.GetParentIndex(BoneIndex);
			}

			OutBoneNames.Reset();
			return false;
		}

		// Position of a generation bone within its retarget chain, which decides which end of the mapped
		// character chain answers for it. Ordered by preference, because a bone can sit in more than one
		// chain and an end match maps far more reliably than an interior one.
		enum class EChainBoneRole : uint8
		{
			End,
			Start,
			Interior,
			NotInChain
		};

		// ChainBoneNamesScratch is scratch storage the caller keeps alive across its chain loop.
		EChainBoneRole GetBoneRoleInChain(const FBoneChain& Chain, const FIKRigSkeleton& Skeleton, FName BoneName,
		                                  TArray<FName>& ChainBoneNamesScratch)
		{
			if (Chain.EndBone.BoneName == BoneName)
			{
				return EChainBoneRole::End;
			}
			if (Chain.StartBone.BoneName == BoneName)
			{
				return EChainBoneRole::Start;
			}

			if (!TryCollectChainBones(Skeleton, Chain.StartBone.BoneName, Chain.EndBone.BoneName, ChainBoneNamesScratch))
			{
				return EChainBoneRole::NotInChain;
			}

			return ChainBoneNamesScratch.Contains(BoneName) ? EChainBoneRole::Interior : EChainBoneRole::NotInChain;
		}

		/**
		 * Whether a section's retargeting has settled enough for a bone name resolve to be final, plus the
		 * pair to translate through when one is needed. A section can be asked mid-flight: its binding may
		 * not have spawned a skeletal mesh component yet, and its pair may not be characterized. Answers
		 * from that window are provisional, and a caller that remembers one freezes a broken mapping.
		 */
		struct FCharacterBoneResolveContext
		{
			// Pair to translate through, or null when nothing needs bridging.
			const FAnimGenOfflineRetargetPair* Pair = nullptr;

			// False while the character mesh or its pair is still unavailable, so the answer is provisional.
			bool bIsSettled = false;
		};

		FCharacterBoneResolveContext GetCharacterBoneResolveContext(UAnimGenOfflineGeneratorSection& Section,
		                                                           ISequencer& Sequencer)
		{
			if (!FAnimGenOfflineEditorHelpers::GetGenerationSkeletalMesh(Section))
			{
				// The generator animates the bound mesh, so generation names are already character names.
				return FCharacterBoneResolveContext{nullptr, true};
			}

			if (!GetCharacterSkeletalMesh(Section, Sequencer))
			{
				// The binding has not resolved a mesh yet, an unspawned spawnable for example.
				return FCharacterBoneResolveContext{nullptr, false};
			}

			const FAnimGenOfflineRetargetPair* Pair = GetRetargetPairForSection(Section, Sequencer);
			if (!Pair)
			{
				// The same mesh, or skeletons that already line up, so there is nothing to translate.
				return FCharacterBoneResolveContext{nullptr, true};
			}

			// An invalid pair means characterization failed or has not run yet, and either way this
			// section's bone names cannot be trusted.
			return FCharacterBoneResolveContext{Pair->bIsValid ? Pair : nullptr, Pair->bIsValid};
		}

		/**
		 * Warns when a target bone nothing drives (no mapped chain, pelvis, root, or pin op target) sits above
		 * chain driven bones, whose rotations compose down from it, for example a clavicle whose chain got lost
		 * on a loose match. The pelvis, the root and pin op targets count as driven. Separately, the full
		 * inventory of undriven bones logs verbose only.
		 */
		void LogUncoveredTargetBones(UIKRetargeter& Retargeter, const UIKRigDefinition& TargetIKRig)
		{
			const UIKRetargeterController* RetargeterController = UIKRetargeterController::GetController(&Retargeter);
			if (!RetargeterController)
			{
				return;
			}
			const FIKRetargetFKChainsOp* FKChainsOp = RetargeterController->GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>();
			if (!FKChainsOp)
			{
				return;
			}

			const FRetargetChainMapping& ChainMapping = FKChainsOp->Settings.ChainMapping;
			const FIKRigSkeleton& TargetSkeleton = TargetIKRig.GetSkeleton();

			TSet<FName> CoveredBones;
			TSet<FName> ChainDrivenBones;
			CoveredBones.Add(TargetIKRig.GetPelvis());
			CoveredBones.Add(TargetIKRig.GetRoot());
			TArray<FName> ChainBoneNames;
			ChainBoneNames.Reserve(16);
			for (const FBoneChain& Chain : TargetIKRig.GetRetargetChains())
			{
				if (ChainMapping.GetChainMappedTo(Chain.ChainName, ERetargetSourceOrTarget::Target).IsNone())
				{
					continue;
				}

				// A chain whose walk does not reach its start bone is skipped outright, because taking its
				// ancestors as chain driven would silence the harmful-ancestor warning below for exactly the
				// loose match it exists to catch.
				if (!TryCollectChainBones(TargetSkeleton, Chain.StartBone.BoneName, Chain.EndBone.BoneName, ChainBoneNames))
				{
					continue;
				}

				for (const FName& ChainBoneName : ChainBoneNames)
				{
					CoveredBones.Add(ChainBoneName);
					ChainDrivenBones.Add(ChainBoneName);
				}
			}

			// Bones a pin op drives take their transform from another bone, so they are covered without belonging to any chain.
			for (const FIKRetargetPinBoneOp* PinBoneOp : Retargeter.GetAllRetargetOpsOfType<FIKRetargetPinBoneOp>())
			{
				if (!PinBoneOp)
				{
					continue;
				}
				for (const FPinBoneData& PinBoneData : PinBoneOp->Settings.BonesToPin)
				{
					CoveredBones.Add(PinBoneData.BoneToCopyTo.BoneName);
				}
			}

			TArray<FString> UncoveredNames;
			for (const FName& BoneName : TargetSkeleton.BoneNames)
			{
				if (!CoveredBones.Contains(BoneName))
				{
					UncoveredNames.Add(BoneName.ToString());
				}
			}

			if (UncoveredNames.IsEmpty())
			{
				return;
			}

			// Undriven leaves and side branches (fingers, twists, prop sockets) are the expected result of
			// mapping onto a smaller source skeleton, so the full inventory stays out of the message log.
			UE_LOGF(LogAnimGenOffline, Verbose,
				"Retargeter '%ls' drives %d of '%ls' bones (mapped chains, pelvis, root, and pin targets) and leaves %d at the retarget pose: %ls.",
				*Retargeter.GetName(), TargetSkeleton.BoneNames.Num() - UncoveredNames.Num(),
				*TargetIKRig.GetName(), UncoveredNames.Num(), *FString::Join(UncoveredNames, TEXT(", ")));

			// The harmful case is an undriven bone with chain driven bones somewhere below it, since chain rotations
			// compose down from it. Only the chain driven bones seed the ancestor walk, and any driven ancestor ends it.
			TSet<FName> UncoveredAncestors;
			for (const FName& ChainDrivenBoneName : ChainDrivenBones)
			{
				int32 BoneIndex = TargetSkeleton.GetBoneIndexFromName(ChainDrivenBoneName);
				while (BoneIndex != INDEX_NONE)
				{
					BoneIndex = TargetSkeleton.GetParentIndex(BoneIndex);
					if (BoneIndex == INDEX_NONE)
					{
						break;
					}
					const FName AncestorName = TargetSkeleton.GetBoneNameFromIndex(BoneIndex);
					if (CoveredBones.Contains(AncestorName))
					{
						break;
					}
					UncoveredAncestors.Add(AncestorName);
				}
			}

			if (UncoveredAncestors.IsEmpty())
			{
				return;
			}

			// Report in skeleton order so parents list before their children.
			TArray<FString> AncestorNames;
			AncestorNames.Reserve(UncoveredAncestors.Num());
			for (const FName& BoneName : TargetSkeleton.BoneNames)
			{
				if (UncoveredAncestors.Contains(BoneName))
				{
					AncestorNames.Add(BoneName.ToString());
				}
			}

			LOG_ANIMGENOFFLINE(Warning,
				TEXT("Retargeter '%s' leaves %d bones of '%s' at the retarget pose even though mapped chains drive bones below them: %s. Each of them rotates everything underneath away from the source."),
				*Retargeter.GetName(), AncestorNames.Num(), *TargetIKRig.GetName(),
				*FString::Join(AncestorNames, TEXT(", ")));
		}

		// Duplicates Asset into a new package under PackagePath, uniquely named from AssetName, mirroring the
		// engine's batch retarget exporter. The package is only marked dirty, saving to disk stays with the
		// user so the surrounding transaction remains undoable. Returns the duplicate callers must wire up.
		UObject* DuplicateAssetIntoNewPackage(UObject* Asset, const FString& AssetName, const FString& PackagePath)
		{
			if (Asset == nullptr)
			{
				return nullptr;
			}
			const FString BasePackageName = PackagePath / AssetName;
			FString UniquePackageName;
			FString UniqueAssetName;
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			AssetTools.CreateUniqueAssetName(BasePackageName, FString(), UniquePackageName, UniqueAssetName);

			FObjectDuplicationParameters DuplicationParameters(Asset, GetTransientPackage());
			DuplicationParameters.DestName = MakeUniqueObjectName(GetTransientPackage(), Asset->GetClass(), *UniqueAssetName);
			// A top level asset needs RF_Public and RF_Standalone or GC collects it straight back out of the
			// package. Set them here rather than inheriting, because the transient sources deliberately lack them.
			DuplicationParameters.ApplyFlags = RF_Public | RF_Standalone | RF_Transactional;
			UObject* DuplicatedAsset = StaticDuplicateObjectEx(DuplicationParameters);
			if (DuplicatedAsset == nullptr)
			{
				return nullptr;
			}
			UPackage* Package = CreatePackage(*UniquePackageName);
			if (Package == nullptr)
			{
				// Without the flags of a top level asset the duplicate is collected like any other transient object.
				DuplicatedAsset->ClearFlags(RF_Public | RF_Standalone);
				DuplicatedAsset->MarkAsGarbage();
				return nullptr;
			}
			DuplicatedAsset->Rename(*UniqueAssetName, Package);
			FAssetRegistryModule::AssetCreated(DuplicatedAsset);
			(void)Package->MarkPackageDirty();

			return DuplicatedAsset;
		}

		// Takes an asset back that DuplicateAssetIntoNewPackage made and that was never saved: out of the asset registry and out
		// of its package, which is left clean. Nothing is collected here, so it is safe inside an open transaction.
		void DiscardCreatedAsset(UObject& Asset)
		{
			UPackage* Package = Asset.GetPackage();
			FAssetRegistryModule::AssetDeleted(&Asset);
			Asset.ClearFlags(RF_Public | RF_Standalone);
			Asset.Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			Asset.MarkAsGarbage();
			if (Package != nullptr && Package != GetTransientPackage())
			{
				Package->SetDirtyFlag(false);
			}
		}

		/**
		 * Applies a generator's required retarget chains to its generation IK Rig. Auto-characterization can
		 * leave bones outside every chain when a skeleton only loosely matches a template, and such bones
		 * freeze at the retarget pose, so generators declare the chains their generation skeleton needs.
		 */
		void ApplyRetargetChainPatches(const UIKRigController& Controller, const UIKRigDefinition& IKRig,
		                               TConstArrayView<FAnimGenOfflineRetargetChainPatch> ChainPatches)
		{
			const FIKRigSkeleton& Skeleton = IKRig.GetSkeleton();
			TArray<FName> ChainBoneNames;
			ChainBoneNames.Reserve(16);
			for (const FAnimGenOfflineRetargetChainPatch& Patch : ChainPatches)
			{
				// The walk rejects the patch on a skeleton missing either bone as well as on hierarchies
				// where the two bones do not share a branch.
				if (!TryCollectChainBones(Skeleton, Patch.StartBoneName, Patch.EndBoneName, ChainBoneNames))
				{
					LOG_ANIMGENOFFLINE(Warning,
						TEXT("IK Rig '%s': retarget chain patch '%s' (%s to %s) does not fit this skeleton, skipped."),
						*IKRig.GetName(), *Patch.ChainName.ToString(),
						*Patch.StartBoneName.ToString(), *Patch.EndBoneName.ToString());
					continue;
				}

				if (IKRig.GetRetargetChainByName(Patch.ChainName))
				{
					Controller.SetRetargetChainStartBone(Patch.ChainName, Patch.StartBoneName);
					Controller.SetRetargetChainEndBone(Patch.ChainName, Patch.EndBoneName);
				}
				else
				{
					Controller.AddRetargetChain(Patch.ChainName, Patch.StartBoneName, Patch.EndBoneName, NAME_None);
				}

				UE_LOGF(LogAnimGenOffline, Log,
					"IK Rig '%ls': applied retarget chain patch '%ls' spanning %ls to %ls.",
					*IKRig.GetName(), *Patch.ChainName.ToString(),
					*Patch.StartBoneName.ToString(), *Patch.EndBoneName.ToString());
			}
		}

		void ExpandGenerationFingerChainsForMissingCharacterMetacarpals(
			const UIKRigController& GenerationController,
			const UIKRigDefinition& GenerationIKRig,
			const UIKRigDefinition& CharacterIKRig)
		{
			struct FFingerChainPair
			{
				FName FingerChainName;
				FName MetacarpalChainName;
			};

			static const FFingerChainPair FingerChainPairs[] =
			{
				{FName("LeftIndex"), FName("LeftIndexMetacarpal")},
				{FName("LeftMiddle"), FName("LeftMiddleMetacarpal")},
				{FName("LeftRing"), FName("LeftRingMetacarpal")},
				{FName("LeftPinky"), FName("LeftPinkyMetacarpal")},
				{FName("RightIndex"), FName("RightIndexMetacarpal")},
				{FName("RightMiddle"), FName("RightMiddleMetacarpal")},
				{FName("RightRing"), FName("RightRingMetacarpal")},
				{FName("RightPinky"), FName("RightPinkyMetacarpal")}
			};

			for (const FFingerChainPair& ChainPair : FingerChainPairs)
			{
				const FBoneChain* GenerationFingerChain = GenerationIKRig.GetRetargetChainByName(ChainPair.FingerChainName);
				const FBoneChain* GenerationMetacarpalChain = GenerationIKRig.GetRetargetChainByName(ChainPair.MetacarpalChainName);
				if (!GenerationFingerChain || !GenerationMetacarpalChain ||
					!CharacterIKRig.GetRetargetChainByName(ChainPair.FingerChainName) ||
					CharacterIKRig.GetRetargetChainByName(ChainPair.MetacarpalChainName))
				{
					continue;
				}

				GenerationController.SetRetargetChainStartBone(
					ChainPair.FingerChainName, GenerationMetacarpalChain->StartBone.BoneName);
			}
		}


		const FBoneChain* FindUniqueMappedChildChain(
			const UIKRigDefinition& IKRig,
			const FRetargetChainMapping& ChainMapping,
			ERetargetSourceOrTarget Side,
			int32 ParentBoneIndex)
		{
			const FIKRigSkeleton& Skeleton = IKRig.GetSkeleton();
			const FBoneChain* ChildChain = nullptr;
			for (const FBoneChain& Chain : IKRig.GetRetargetChains())
			{
				if (ChainMapping.GetChainMappedTo(Chain.ChainName, Side).IsNone())
				{
					continue;
				}

				const int32 BoneIndex = Skeleton.GetBoneIndexFromName(Chain.StartBone.BoneName);
				if (BoneIndex == INDEX_NONE || Skeleton.GetParentIndex(BoneIndex) != ParentBoneIndex)
				{
					continue;
				}

				if (ChildChain)
				{
					return nullptr;
				}
				ChildChain = &Chain;
			}
			return ChildChain;
		}

		// Auto-characterizes Mesh into a fresh transient IK Rig, mirroring the engine's FProceduralRetargetAssets.
		UIKRigDefinition* BuildIKRig(USkeletalMesh* Mesh, const TCHAR* NameHint, FAutoCharacterizeResults& OutResults,
		                             TConstArrayView<FAnimGenOfflineRetargetChainPatch> ChainPatches)
		{
			const FName UniqueName = MakeUniqueObjectName(GetTransientPackage(), UIKRigDefinition::StaticClass(),
				FName(NameHint), EUniqueObjectNameOptions::GloballyUnique);
			// The cache's FGCObject hook owns the lifetime. RF_Standalone would make this immortal in the editor,
			// and its hard mesh reference would then pin every characterized skeletal mesh for the session.
			UIKRigDefinition* IKRig = NewObject<UIKRigDefinition>(GetTransientPackage(), UniqueName, RF_Public);

			const UIKRigController* Controller = UIKRigController::GetController(IKRig);
			if (!Controller || !Controller->SetSkeletalMesh(Mesh))
			{
				return nullptr;
			}
			Controller->AutoGenerateRetargetDefinition(OutResults);
			Controller->SetRetargetDefinition(OutResults.AutoRetargetDefinition.RetargetDefinition);
			ApplyRetargetChainPatches(*Controller, *IKRig, ChainPatches);

			if (OutResults.bUsedTemplate)
			{
				FAutoFBIKResults IKResults;
				Controller->AutoGenerateFBIK(IKResults);
			}

			return IKRig;
		}

		/**
		 * One direction of the pair. The retarget-pose fields matter for round-trip fidelity: a retarget
		 * pose is the frame a chain's rotations are measured against, so if the two directions disagree
		 * about a skeleton's pose their alignment offsets do not cancel and the round trip drifts. Exactly
		 * one skeleton is aligned, and both directions then reference that same pose.
		 */
		struct FRetargeterBuildParams
		{
			UIKRigDefinition* SourceIKRig = nullptr;
			UIKRigDefinition* TargetIKRig = nullptr;
			const FAutoCharacterizeResults* SourceResults = nullptr;
			const FAutoCharacterizeResults* TargetResults = nullptr;
			const TCHAR* NameHint = nullptr;

			// Align this direction's target skeleton, and report the pose back so the other direction can
			// reuse it. Set on the direction whose target is the generation skeleton.
			bool bAlignTargetPose = false;

			// Pose to install on this direction's source skeleton, so both directions agree on it. Null
			// leaves the source at its reference pose, which is correct for the unaligned skeleton.
			const FIKRetargetPose* SourcePose = nullptr;

			// Chain patches of the generation skeleton. Their bone mapping applies in both directions,
			// their pose alignment only while bAlignTargetPose is set.
			TConstArrayView<FAnimGenOfflineRetargetChainPatch> GenerationChainPatches;

			// Side of this direction the generation skeleton is on.
			ERetargetSourceOrTarget GenerationSide = ERetargetSourceOrTarget::Source;
		};

		/**
		 * Collects the bones of the chains a generator marked KeepReferencePose into OutBoneNames. The chain
		 * is read from the IK Rig by name, so the bones are the ones the rig really spans. The pelvis is added
		 * when such a chain hangs off it through bones that no chain drives, because the pelvis is aligned
		 * from the spine direction and rotating it turns the chain away from its reference pose.
		 */
		void CollectReferencePoseBones(const UIKRigDefinition& IKRig,
		                               TConstArrayView<FAnimGenOfflineRetargetChainPatch> ChainPatches,
		                               TArray<FName>& OutBoneNames)
		{
			OutBoneNames.Reset();

			const FIKRigSkeleton& Skeleton = IKRig.GetSkeleton();
			TArray<FName> ChainBoneNames;
			ChainBoneNames.Reserve(16);
			TSet<FName> AllChainBones;
			for (const FBoneChain& Chain : IKRig.GetRetargetChains())
			{
				if (TryCollectChainBones(Skeleton, Chain.StartBone.BoneName, Chain.EndBone.BoneName, ChainBoneNames))
				{
					AllChainBones.Append(ChainBoneNames);
				}
			}

			for (const FAnimGenOfflineRetargetChainPatch& Patch : ChainPatches)
			{
				if (Patch.PoseAlignment != EAnimGenOfflineRetargetPoseAlignment::KeepReferencePose)
				{
					continue;
				}

				const FBoneChain* Chain = IKRig.GetRetargetChainByName(Patch.ChainName);
				if (!Chain || !TryCollectChainBones(Skeleton, Chain->StartBone.BoneName, Chain->EndBone.BoneName, ChainBoneNames))
				{
					continue;
				}
				for (const FName& ChainBoneName : ChainBoneNames)
				{
					OutBoneNames.AddUnique(ChainBoneName);
				}

				int32 AncestorIndex = Skeleton.GetParentIndex(Skeleton.GetBoneIndexFromName(Chain->StartBone.BoneName));
				while (AncestorIndex != INDEX_NONE)
				{
					const FName AncestorName = Skeleton.GetBoneNameFromIndex(AncestorIndex);
					if (AncestorName == IKRig.GetPelvis())
					{
						OutBoneNames.AddUnique(AncestorName);
						break;
					}
					if (AllChainBones.Contains(AncestorName))
					{
						break;
					}
					AncestorIndex = Skeleton.GetParentIndex(AncestorIndex);
				}
			}
		}

		// Collects the bones of the chains a generator marked AlignElevationToCharacter into OutBoneNames.
		void CollectElevationAlignedBones(const UIKRigDefinition& IKRig,
		                                  TConstArrayView<FAnimGenOfflineRetargetChainPatch> ChainPatches,
		                                  TArray<FName>& OutBoneNames)
		{
			OutBoneNames.Reset();

			const FIKRigSkeleton& Skeleton = IKRig.GetSkeleton();
			TArray<FName> ChainBoneNames;
			ChainBoneNames.Reserve(16);
			for (const FAnimGenOfflineRetargetChainPatch& Patch : ChainPatches)
			{
				if (Patch.PoseAlignment != EAnimGenOfflineRetargetPoseAlignment::AlignElevationToCharacter)
				{
					continue;
				}

				const FBoneChain* Chain = IKRig.GetRetargetChainByName(Patch.ChainName);
				if (!Chain || !TryCollectChainBones(Skeleton, Chain->StartBone.BoneName, Chain->EndBone.BoneName, ChainBoneNames))
				{
					continue;
				}
				for (const FName& ChainBoneName : ChainBoneNames)
				{
					OutBoneNames.AddUnique(ChainBoneName);
				}
			}
		}

		// The last bone of a character chain whose rotation the last bone of a generation chain takes over.
		struct FChainEndPin
		{
			FName CharacterBoneName;
			FName GenerationBoneName;
		};

		/**
		 * Applies the bone mapping of the generation chain patches to the FK chain settings of one direction.
		 * OneToOne pairs the bones in order when the mapped character chain has the same number of bones.
		 * OneToOneFromStart also pairs them when the character chain has more bones. Onto the character, the
		 * extra character bones then follow the last generation bone. Onto the generation skeleton, pairing in
		 * order alone would drop what the extra character bones do, so OutChainEndPins lists the chains whose
		 * last generation bone has to take the rotation of the last character bone. Every other bone count
		 * keeps spreading by position along the chain. The settings are stored per target chain, so with the
		 * generation skeleton on the source side the setting goes onto the character chain the generation
		 * chain is mapped to.
		 */
		void ApplyChainBoneMappings(FIKRetargetFKChainsOp& FKChainsOp,
		                            const UIKRigDefinition& GenerationIKRig,
		                            const UIKRigDefinition& CharacterIKRig,
		                            TConstArrayView<FAnimGenOfflineRetargetChainPatch> GenerationChainPatches,
		                            ERetargetSourceOrTarget GenerationSide,
		                            TArray<FChainEndPin>& OutChainEndPins)
		{
			OutChainEndPins.Reset();
			const bool bGenerationIsTarget = GenerationSide == ERetargetSourceOrTarget::Target;
			if (bGenerationIsTarget)
			{
				OutChainEndPins.Reserve(GenerationChainPatches.Num());
			}

			TArray<FName> ChainBoneNames;
			ChainBoneNames.Reserve(16);
			for (const FAnimGenOfflineRetargetChainPatch& Patch : GenerationChainPatches)
			{
				if (Patch.BoneMapping == EAnimGenOfflineRetargetBoneMapping::Interpolated)
				{
					continue;
				}

				const FName CharacterChainName = FKChainsOp.Settings.ChainMapping.GetChainMappedTo(Patch.ChainName, GenerationSide);
				const FBoneChain* GenerationChain = GenerationIKRig.GetRetargetChainByName(Patch.ChainName);
				const FBoneChain* CharacterChain = CharacterIKRig.GetRetargetChainByName(CharacterChainName);
				if (!GenerationChain || !CharacterChain)
				{
					continue;
				}

				if (!TryCollectChainBones(GenerationIKRig.GetSkeleton(), GenerationChain->StartBone.BoneName,
					GenerationChain->EndBone.BoneName, ChainBoneNames))
				{
					continue;
				}
				const int32 NumGenerationBones = ChainBoneNames.Num();
				if (!TryCollectChainBones(CharacterIKRig.GetSkeleton(), CharacterChain->StartBone.BoneName,
					CharacterChain->EndBone.BoneName, ChainBoneNames) || ChainBoneNames.Num() < NumGenerationBones)
				{
					continue;
				}
				const bool bCharacterHasExtraBones = ChainBoneNames.Num() > NumGenerationBones;
				if (bCharacterHasExtraBones && Patch.BoneMapping != EAnimGenOfflineRetargetBoneMapping::OneToOneFromStart)
				{
					continue;
				}

				const FName TargetChainName = bGenerationIsTarget ? Patch.ChainName : CharacterChainName;
				FRetargetFKChainSettings* ChainSettings = FKChainsOp.Settings.ChainsToRetarget.FindByPredicate(
					[TargetChainName](const FRetargetFKChainSettings& Candidate)
					{
						return Candidate.TargetChainName == TargetChainName;
					});
				if (!ChainSettings)
				{
					ChainSettings = &FKChainsOp.Settings.ChainsToRetarget.Emplace_GetRef(TargetChainName);
				}
				ChainSettings->RotationMode = EFKChainRotationMode::OneToOne;

				if (bGenerationIsTarget && bCharacterHasExtraBones)
				{
					OutChainEndPins.Add({CharacterChain->EndBone.BoneName, GenerationChain->EndBone.BoneName});
				}
			}
		}

		/**
		 * Adds a pin bone op that gives each pinned generation bone the rotation of its character bone, keeping
		 * the offset the two have in the reference pose, and carries the bones below along. The FK chains op
		 * poses every chain relative to its parent chain, so the chains below a pinned bone have to turn with
		 * it. The op runs right after the FK chains op, so the IK pass still sees the corrected pose, which
		 * also puts it ahead of the pin bone op a characterization template adds. The retargeter has the
		 * character on its source side.
		 */
		void AddChainEndPinOp(UIKRetargeter& Retargeter, const UIKRetargeterController& Controller,
		                      TConstArrayView<FChainEndPin> ChainEndPins)
		{
			if (ChainEndPins.IsEmpty())
			{
				return;
			}

			const int32 PinOpIndex = Controller.AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
			FInstancedStruct* PinOpStruct = PinOpIndex != INDEX_NONE ? Controller.GetRetargetOpStructAtIndex(PinOpIndex) : nullptr;
			if (!PinOpStruct)
			{
				return;
			}
			FIKRetargetPinBoneOp* PinBoneOp = PinOpStruct->GetMutablePtr<FIKRetargetPinBoneOp>();
			if (!PinBoneOp)
			{
				return;
			}
			PinBoneOp->Settings.SkeletonToCopyFrom = ERetargetSourceOrTarget::Source;
			PinBoneOp->Settings.bCopyTranslation = false;
			PinBoneOp->Settings.bCopyScale = false;
			PinBoneOp->Settings.bCopyRotation = true;
			PinBoneOp->Settings.RotationMode = EPinBoneRotationMode::MaintainOffsetFromBoneToCopyFrom;
			PinBoneOp->Settings.bPropagateToChildren = true;
			PinBoneOp->Settings.BonesToPin.Reserve(ChainEndPins.Num());
			for (const FChainEndPin& ChainEndPin : ChainEndPins)
			{
				FPinBoneData PinBoneData;
				PinBoneData.BoneToCopyFrom.BoneName = ChainEndPin.CharacterBoneName;
				PinBoneData.BoneToCopyTo.BoneName = ChainEndPin.GenerationBoneName;
				PinBoneOp->Settings.BonesToPin.Add(PinBoneData);
			}
			Controller.SetOpName(FName("Pin Chain Ends"), PinOpIndex);

			const int32 FKChainsOpIndex = Retargeter.GetRetargetOps().IndexOfByPredicate(
				[](const FInstancedStruct& OpStruct)
				{
					const UScriptStruct* OpType = OpStruct.GetScriptStruct();
					return OpType && OpType->IsChildOf(FIKRetargetFKChainsOp::StaticStruct());
				});
			if (FKChainsOpIndex == INDEX_NONE || (PinOpIndex != FKChainsOpIndex + 1 && !Controller.MoveRetargetOpInStack(PinOpIndex, FKChainsOpIndex + 1)))
			{
				UE_LOGF(LogAnimGenOffline, Warning, "The chain end pin of retargeter '%ls' could not be placed after its FK chains op.",
					*Retargeter.GetName());
			}
		}

		/**
		 * Adds an op that poses the single bone chains a generator marked AlignElevationToCharacter from the
		 * heading, elevation and roll of their source bone, in both retarget directions. Such a bone points
		 * another way on the two skeletons, so the world rotation the FK chains op hands over is not the same
		 * motion: a roll of one bone swings the other. The op runs after the FK chains op and after the chain
		 * end pin, which still turns the parent of such a bone, and ahead of the IK pass.
		 */
		void AddBoneDirectionOp(UIKRetargeter& Retargeter,
		                        const UIKRetargeterController& Controller,
		                        const UIKRigDefinition& GenerationIKRig,
		                        const UIKRigDefinition& CharacterIKRig,
		                        TConstArrayView<FAnimGenOfflineRetargetChainPatch> GenerationChainPatches,
		                        ERetargetSourceOrTarget GenerationSide)
		{
			const FIKRetargetFKChainsOp* FKChainsOp = Controller.GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>();
			if (!FKChainsOp)
			{
				return;
			}

			const bool bGenerationIsSource = GenerationSide == ERetargetSourceOrTarget::Source;
			const ERetargetSourceOrTarget CharacterSide = bGenerationIsSource ? ERetargetSourceOrTarget::Target : ERetargetSourceOrTarget::Source;
			const FRetargetChainMapping& ChainMapping = FKChainsOp->Settings.ChainMapping;
			const FIKRigSkeleton& GenerationSkeleton = GenerationIKRig.GetSkeleton();
			const FIKRigSkeleton& CharacterSkeleton = CharacterIKRig.GetSkeleton();

			TArray<FAnimGenOfflineRetargetBoneDirectionPair> BonePairs;
			BonePairs.Reserve(GenerationChainPatches.Num());
			for (const FAnimGenOfflineRetargetChainPatch& Patch : GenerationChainPatches)
			{
				if (Patch.PoseAlignment != EAnimGenOfflineRetargetPoseAlignment::AlignElevationToCharacter)
				{
					continue;
				}

				const FBoneChain* GenerationChain = GenerationIKRig.GetRetargetChainByName(Patch.ChainName);
				const FBoneChain* CharacterChain = CharacterIKRig.GetRetargetChainByName(
					ChainMapping.GetChainMappedTo(Patch.ChainName, GenerationSide));
				if (!GenerationChain || !CharacterChain ||
					GenerationChain->StartBone.BoneName != GenerationChain->EndBone.BoneName ||
					CharacterChain->StartBone.BoneName != CharacterChain->EndBone.BoneName)
				{
					continue;
				}

				const int32 GenerationBoneIndex = GenerationSkeleton.GetBoneIndexFromName(GenerationChain->StartBone.BoneName);
				const int32 CharacterBoneIndex = CharacterSkeleton.GetBoneIndexFromName(CharacterChain->StartBone.BoneName);
				if (GenerationBoneIndex == INDEX_NONE || CharacterBoneIndex == INDEX_NONE)
				{
					continue;
				}

				// The direction of a bone runs to the start of the one mapped chain below it, as in the pose alignment.
				const FBoneChain* GenerationChildChain = FindUniqueMappedChildChain(GenerationIKRig, ChainMapping, GenerationSide, GenerationBoneIndex);
				const FBoneChain* CharacterChildChain = FindUniqueMappedChildChain(CharacterIKRig, ChainMapping, CharacterSide, CharacterBoneIndex);
				if (!GenerationChildChain || !CharacterChildChain ||
					ChainMapping.GetChainMappedTo(GenerationChildChain->ChainName, GenerationSide) != CharacterChildChain->ChainName)
				{
					continue;
				}

				FAnimGenOfflineRetargetBoneDirectionPair& BonePair = BonePairs.AddDefaulted_GetRef();
				BonePair.SourceBone = bGenerationIsSource ? GenerationChain->StartBone.BoneName : CharacterChain->StartBone.BoneName;
				BonePair.SourceChildBone = bGenerationIsSource ? GenerationChildChain->StartBone.BoneName : CharacterChildChain->StartBone.BoneName;
				BonePair.TargetBone = bGenerationIsSource ? CharacterChain->StartBone.BoneName : GenerationChain->StartBone.BoneName;
				BonePair.TargetChildBone = bGenerationIsSource ? CharacterChildChain->StartBone.BoneName : GenerationChildChain->StartBone.BoneName;
			}

			if (BonePairs.IsEmpty())
			{
				return;
			}

			const int32 DirectionOpIndex = Controller.AddRetargetOp(FAnimGenOfflineRetargetBoneDirectionOp::StaticStruct());
			FInstancedStruct* DirectionOpStruct = DirectionOpIndex != INDEX_NONE ? Controller.GetRetargetOpStructAtIndex(DirectionOpIndex) : nullptr;
			if (!DirectionOpStruct)
			{
				return;
			}
			FAnimGenOfflineRetargetBoneDirectionOp* DirectionOp = DirectionOpStruct->GetMutablePtr<FAnimGenOfflineRetargetBoneDirectionOp>();
			if (!DirectionOp)
			{
				return;
			}
			DirectionOp->Settings.BonePairs = MoveTemp(BonePairs);
			Controller.SetOpName(FName("Transfer Bone Directions"), DirectionOpIndex);

			const TArray<FInstancedStruct>& RetargetOps = Retargeter.GetRetargetOps();
			const int32 FKChainsOpIndex = RetargetOps.IndexOfByPredicate(
				[](const FInstancedStruct& OpStruct)
				{
					const UScriptStruct* OpType = OpStruct.GetScriptStruct();
					return OpType && OpType->IsChildOf(FIKRetargetFKChainsOp::StaticStruct());
				});

			// Only the chain end pin is ever moved right behind the FK chains op, so a pin bone op found there is that one.
			int32 WantedOpIndex = FKChainsOpIndex + 1;
			if (FKChainsOpIndex != INDEX_NONE && WantedOpIndex != DirectionOpIndex && RetargetOps.IsValidIndex(WantedOpIndex))
			{
				const UScriptStruct* NextOpType = RetargetOps[WantedOpIndex].GetScriptStruct();
				if (NextOpType && NextOpType->IsChildOf(FIKRetargetPinBoneOp::StaticStruct()))
				{
					++WantedOpIndex;
				}
			}
			if (FKChainsOpIndex == INDEX_NONE || (DirectionOpIndex != WantedOpIndex && !Controller.MoveRetargetOpInStack(DirectionOpIndex, WantedOpIndex)))
			{
				UE_LOGF(LogAnimGenOffline, Warning, "The bone direction op of retargeter '%ls' could not be placed after its FK chains op.",
					*Retargeter.GetName());
			}
		}

		// Aligns the mapped chain bones below the reference pose bones from scratch. Their offsets were found
		// under ancestors that have since returned to the reference pose, so they no longer fit their source chain.
		void RealignBonesBelowReferencePose(const UIKRetargeterController& Controller, const UIKRigDefinition& TargetIKRig,
		                                    TConstArrayView<FName> ReferencePoseBones)
		{
			const FIKRetargetFKChainsOp* FKChainsOp = Controller.GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>();
			if (!FKChainsOp)
			{
				return;
			}

			const FRetargetChainMapping& ChainMapping = FKChainsOp->Settings.ChainMapping;
			const FIKRigSkeleton& Skeleton = TargetIKRig.GetSkeleton();
			const auto HasReferencePoseAncestor = [&Skeleton, ReferencePoseBones](FName BoneName)
			{
				int32 AncestorIndex = Skeleton.GetParentIndex(Skeleton.GetBoneIndexFromName(BoneName));
				while (AncestorIndex != INDEX_NONE)
				{
					if (ReferencePoseBones.Contains(Skeleton.GetBoneNameFromIndex(AncestorIndex)))
					{
						return true;
					}
					AncestorIndex = Skeleton.GetParentIndex(AncestorIndex);
				}
				return false;
			};

			TArray<FName> ChainBoneNames;
			ChainBoneNames.Reserve(16);
			TArray<FName> BonesToAlign;
			BonesToAlign.Reserve(Skeleton.BoneNames.Num());
			for (const FBoneChain& Chain : TargetIKRig.GetRetargetChains())
			{
				if (ChainMapping.GetChainMappedTo(Chain.ChainName, ERetargetSourceOrTarget::Target).IsNone() ||
					!TryCollectChainBones(Skeleton, Chain.StartBone.BoneName, Chain.EndBone.BoneName, ChainBoneNames))
				{
					continue;
				}
				for (const FName& ChainBoneName : ChainBoneNames)
				{
					if (!ReferencePoseBones.Contains(ChainBoneName) && HasReferencePoseAncestor(ChainBoneName))
					{
						BonesToAlign.AddUnique(ChainBoneName);
					}
				}
			}

			if (BonesToAlign.IsEmpty())
			{
				return;
			}
			const FName TargetPoseName = Controller.GetCurrentRetargetPoseName(ERetargetSourceOrTarget::Target);
			Controller.ResetRetargetPose(TargetPoseName, BonesToAlign, ERetargetSourceOrTarget::Target);
			Controller.AutoAlignBones(BonesToAlign, ERetargetAutoAlignMethod::ChainToChain, ERetargetSourceOrTarget::Target);
		}

		// Builds one direction's retargeter from two already-characterized IK Rigs. OutAlignedTargetPose
		// receives the aligned target pose when Params.bAlignTargetPose is set, and is otherwise untouched.
		UIKRetargeter* BuildRetargeter(const FRetargeterBuildParams& Params, FIKRetargetPose* OutAlignedTargetPose)
		{
			UIKRigDefinition* SourceIKRig = Params.SourceIKRig;
			UIKRigDefinition* TargetIKRig = Params.TargetIKRig;
			if (!SourceIKRig || !TargetIKRig || !Params.SourceResults || !Params.TargetResults)
			{
				return nullptr;
			}
			const FAutoCharacterizeResults& SourceResults = *Params.SourceResults;
			const FAutoCharacterizeResults& TargetResults = *Params.TargetResults;

			const FName UniqueName = MakeUniqueObjectName(GetTransientPackage(), UIKRetargeter::StaticClass(),
				FName(Params.NameHint), EUniqueObjectNameOptions::GloballyUnique);
			// As with the IK Rigs, the cache's FGCObject hook owns the lifetime and RF_Standalone would make this
			// immortal in the editor.
			UIKRetargeter* Retargeter = NewObject<UIKRetargeter>(GetTransientPackage(), UniqueName, RF_Public);

			const UIKRetargeterController* Controller = UIKRetargeterController::GetController(Retargeter);
			if (!Controller)
			{
				return nullptr;
			}
			FScopedReinitializeIKRetargeter Reinitialize(Controller, ERetargetRefreshMode::ProcessorAndOpStack);

			Controller->SetIKRig(ERetargetSourceOrTarget::Source, SourceIKRig);
			Controller->SetIKRig(ERetargetSourceOrTarget::Target, TargetIKRig);

			// The default op stack has to exist before the retarget pose is generated, because the pose
			// generation reads the first op's chain mapping.
			Controller->RemoveAllOps();
			Controller->AddDefaultOps();

			if (FIKRetargetPelvisMotionOp* PelvisMotionOp = Controller->GetFirstRetargetOpOfType<FIKRetargetPelvisMotionOp>())
			{
				PelvisMotionOp->Settings.BlendToAbsoluteOffset = FVector::OneVector;
			}

			TArray<FChainEndPin> ChainEndPins;
			const bool bGenerationIsTarget = Params.GenerationSide == ERetargetSourceOrTarget::Target;

			// Exact mapping only. Fuzzy matching is the editor default but it happily maps toes to fingers.
			if (FIKRetargetFKChainsOp* FKChainsOp = Controller->GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>())
			{
				constexpr bool bForceRemap = true;
				FKChainsOp->Settings.ChainMapping.AutoMapChains(EAutoMapChainType::Exact, bForceRemap);
				ApplyChainBoneMappings(*FKChainsOp, bGenerationIsTarget ? *TargetIKRig : *SourceIKRig,
					bGenerationIsTarget ? *SourceIKRig : *TargetIKRig, Params.GenerationChainPatches, Params.GenerationSide, ChainEndPins);
			}

			if (Params.bAlignTargetPose)
			{
				const FName TargetPoseName = Controller->GetCurrentRetargetPoseName(ERetargetSourceOrTarget::Target);
				Controller->ResetRetargetPose(TargetPoseName, TArray<FName>(), ERetargetSourceOrTarget::Target);
				Controller->AutoAlignAllBones(ERetargetSourceOrTarget::Target);

				// Chains the generator keeps at their reference pose lose their alignment again. The mapped bones
				// below them are then aligned from scratch, because their offsets belonged to the aligned ancestors.
				TArray<FName> ReferencePoseBones;
				if (bGenerationIsTarget)
				{
					CollectReferencePoseBones(*TargetIKRig, Params.GenerationChainPatches, ReferencePoseBones);
				}
				if (!ReferencePoseBones.IsEmpty())
				{
					Controller->ResetRetargetPose(TargetPoseName, ReferencePoseBones, ERetargetSourceOrTarget::Target);
					RealignBonesBelowReferencePose(*Controller, *TargetIKRig, ReferencePoseBones);
				}

				// Templates list bones that must keep their flat retarget pose, typically biped feet, so undo
				// the auto alignment for those immediately after aligning everything else.
				const TArray<FName>& BonesToExcludeFromAutoPose = TargetResults.AutoRetargetDefinition.BonesToExcludeFromAutoPose;
				ReferencePoseBones.Append(BonesToExcludeFromAutoPose);
				TArray<FName> ElevationAlignedBones;
				if (bGenerationIsTarget)
				{
					CollectElevationAlignedBones(*TargetIKRig, Params.GenerationChainPatches, ElevationAlignedBones);
				}
				AlignSingleBoneRetargetChains(*Retargeter, *Controller, ReferencePoseBones, ElevationAlignedBones);
				if (!BonesToExcludeFromAutoPose.IsEmpty())
				{
					Controller->ResetRetargetPose(TargetPoseName, BonesToExcludeFromAutoPose, ERetargetSourceOrTarget::Target);
				}

				if (OutAlignedTargetPose)
				{
					*OutAlignedTargetPose = Controller->GetCurrentRetargetPose(ERetargetSourceOrTarget::Target);
				}
			}

			if (Params.SourcePose)
			{
				Controller->GetCurrentRetargetPose(ERetargetSourceOrTarget::Source) = *Params.SourcePose;
			}

			// The IK pass always runs, since FK chains alone never solve positions and hands and feet then
			// drift off their authored targets. Explicit because the engine's own auto-retarget path disables it.
			if (FIKRetargetRunIKRigOp* RunIKRigOp = Controller->GetFirstRetargetOpOfType<FIKRetargetRunIKRigOp>())
			{
				RunIKRigOp->SetEnabled(true);
			}

			if (FIKRetargetRootMotionOp* RootMotionOp = Controller->GetFirstRetargetOpOfType<FIKRetargetRootMotionOp>())
			{
				const FName TargetSkeletonRoot = TargetIKRig->GetSkeleton().BoneNames.IsEmpty()
					? NAME_None
					: TargetIKRig->GetSkeleton().BoneNames[0];
				const FName TargetPelvis = TargetResults.AutoRetargetDefinition.RetargetDefinition.PelvisBone;
				if (TargetSkeletonRoot != TargetPelvis)
				{
					// A source without a dedicated root bone has no root motion to copy, so synthesize it from
					// the retargeted pelvis instead.
					const FName SourceSkeletonRoot = SourceIKRig->GetSkeleton().BoneNames.IsEmpty()
						? NAME_None
						: SourceIKRig->GetSkeleton().BoneNames[0];
					const FName SourcePelvis = SourceResults.AutoRetargetDefinition.RetargetDefinition.PelvisBone;
					if (SourceSkeletonRoot == SourcePelvis)
					{
						RootMotionOp->Settings.RootMotionSource = ERootMotionSource::GenerateFromTargetPelvis;
						RootMotionOp->Settings.RootHeightSource = ERootMotionHeightSource::SnapToGround;
						RootMotionOp->Settings.bRotateWithPelvis = true;
						RootMotionOp->Settings.bMaintainOffsetFromPelvis = true;
					}
				}
				else
				{
					// The pelvis is the root, so the pelvis op already moves the whole character.
					RootMotionOp->SetEnabled(false);
				}
			}

			const TArray<FBoneToPin>& AllBonesToPin = TargetResults.AutoRetargetDefinition.BonesToPin.GetBonesToPin();
			if (!AllBonesToPin.IsEmpty())
			{
				Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
				if (FIKRetargetPinBoneOp* PinBoneOp = Controller->GetFirstRetargetOpOfType<FIKRetargetPinBoneOp>())
				{
					PinBoneOp->Settings.TranslationMode = EPinBoneTranslationMode::CopyGlobalPosition;
					PinBoneOp->Settings.RotationMode = EPinBoneRotationMode::CopyGlobalRotation;
					PinBoneOp->Settings.BonesToPin.Reserve(AllBonesToPin.Num());
					for (const FBoneToPin& BoneToPin : AllBonesToPin)
					{
						FPinBoneData PinBoneData;
						PinBoneData.BoneToCopyFrom.BoneName = BoneToPin.BoneToPinTo;
						PinBoneData.BoneToCopyTo.BoneName = BoneToPin.BoneToPin;
						PinBoneOp->Settings.BonesToPin.Add(PinBoneData);
					}
				}
			}

			AddChainEndPinOp(*Retargeter, *Controller, ChainEndPins);
			AddBoneDirectionOp(*Retargeter, *Controller, bGenerationIsTarget ? *TargetIKRig : *SourceIKRig,
				bGenerationIsTarget ? *SourceIKRig : *TargetIKRig, Params.GenerationChainPatches, Params.GenerationSide);

			return Retargeter;
		}
	}


	void AlignSingleBoneRetargetChains(
		UIKRetargeter& Retargeter,
		const UIKRetargeterController& Controller,
		TConstArrayView<FName> ExcludedBones,
		TConstArrayView<FName> ElevationOnlyBones)
	{
		const UIKRigDefinition* SourceIKRig = Controller.GetIKRig(ERetargetSourceOrTarget::Source);
		const UIKRigDefinition* TargetIKRig = Controller.GetIKRig(ERetargetSourceOrTarget::Target);
		const FIKRetargetFKChainsOp* FKChainsOp = Controller.GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>();
		if (!SourceIKRig || !TargetIKRig || !FKChainsOp)
		{
			return;
		}

		struct FSingleBoneAlignment
		{
			int32 TargetBoneIndex;
			FName TargetBone;
			FName SourceBone;
			FName TargetChild;
			FName SourceChild;
		};

		const FRetargetChainMapping& ChainMapping = FKChainsOp->Settings.ChainMapping;
		const FIKRigSkeleton& SourceSkeleton = SourceIKRig->GetSkeleton();
		const FIKRigSkeleton& TargetSkeleton = TargetIKRig->GetSkeleton();
		TArray<FSingleBoneAlignment> Alignments;
		Alignments.Reserve(TargetIKRig->GetRetargetChains().Num());
		for (const FBoneChain& TargetChain : TargetIKRig->GetRetargetChains())
		{
			const FName TargetBone = TargetChain.StartBone.BoneName;
			if (TargetBone != TargetChain.EndBone.BoneName || ExcludedBones.Contains(TargetBone) ||
				TargetBone == TargetIKRig->GetRoot() || TargetBone == TargetIKRig->GetPelvis())
			{
				continue;
			}

			const FName SourceChainName = ChainMapping.GetChainMappedTo(TargetChain.ChainName, ERetargetSourceOrTarget::Target);
			const FBoneChain* SourceChain = SourceIKRig->GetRetargetChainByName(SourceChainName);
			if (!SourceChain || SourceChain->StartBone.BoneName != SourceChain->EndBone.BoneName ||
				SourceChain->StartBone.BoneName == SourceIKRig->GetRoot() ||
				SourceChain->StartBone.BoneName == SourceIKRig->GetPelvis())
			{
				continue;
			}

			const int32 SourceBoneIndex = SourceSkeleton.GetBoneIndexFromName(SourceChain->StartBone.BoneName);
			const int32 TargetBoneIndex = TargetSkeleton.GetBoneIndexFromName(TargetBone);
			if (SourceBoneIndex == INDEX_NONE || TargetBoneIndex == INDEX_NONE)
			{
				continue;
			}

			const FBoneChain* SourceChildChain = FindUniqueMappedChildChain(
				*SourceIKRig, ChainMapping, ERetargetSourceOrTarget::Source, SourceBoneIndex);
			const FBoneChain* TargetChildChain = FindUniqueMappedChildChain(
				*TargetIKRig, ChainMapping, ERetargetSourceOrTarget::Target, TargetBoneIndex);
			if (!SourceChildChain || !TargetChildChain ||
				ChainMapping.GetChainMappedTo(TargetChildChain->ChainName, ERetargetSourceOrTarget::Target) != SourceChildChain->ChainName)
			{
				continue;
			}

			Alignments.Add({TargetBoneIndex, TargetBone, SourceChain->StartBone.BoneName,
				TargetChildChain->StartBone.BoneName, SourceChildChain->StartBone.BoneName});
		}

		if (Alignments.IsEmpty())
		{
			return;
		}
		Alignments.Sort([](const FSingleBoneAlignment& Left, const FSingleBoneAlignment& Right)
		{
			return Left.TargetBoneIndex < Right.TargetBoneIndex;
		});

		FRetargetProfile Profile;
		Profile.FillProfileWithAssetSettings(&Retargeter);
		FRetargetInitParameters Init;
		Init.SourceSkeletalMesh = SourceIKRig->GetPreviewMesh();
		Init.TargetSkeletalMesh = TargetIKRig->GetPreviewMesh();
		if (!Init.TargetSkeletalMesh)
		{
			return;
		}
		Init.RetargeterAsset = &Retargeter;
		Init.CustomProfile = &Profile;
		Init.bSuppressWarnings = true;
		FIKRetargetProcessor Processor;
		Processor.Initialize(Init);
		if (!Processor.IsInitialized())
		{
			return;
		}

		const FName TargetPoseName = Controller.GetCurrentRetargetPoseName(ERetargetSourceOrTarget::Target);
		const FReferenceSkeleton& TargetReferenceSkeleton = Init.TargetSkeletalMesh->GetRefSkeleton();
		TArray<FName> DescendantBones;
		DescendantBones.Reserve(TargetReferenceSkeleton.GetNum());
		for (const FSingleBoneAlignment& Alignment : Alignments)
		{
			Processor.UpdateRetargetPoseAtRuntime(TargetPoseName, ERetargetSourceOrTarget::Target);
			const FTransform SourceTransform = Processor.GetRetargetPoseBoneTransform(
				Alignment.SourceBone, ERetargetSourceOrTarget::Source, ERetargetBoneSpace::Global);
			const FTransform TargetTransform = Processor.GetRetargetPoseBoneTransform(
				Alignment.TargetBone, ERetargetSourceOrTarget::Target, ERetargetBoneSpace::Global);
			const FVector SourceDirection = (Processor.GetRetargetPoseBoneTransform(
				Alignment.SourceChild, ERetargetSourceOrTarget::Source, ERetargetBoneSpace::Global).GetLocation()
				- SourceTransform.GetLocation()).GetSafeNormal();
			const FVector TargetDirection = (Processor.GetRetargetPoseBoneTransform(
				Alignment.TargetChild, ERetargetSourceOrTarget::Target, ERetargetBoneSpace::Global).GetLocation()
				- TargetTransform.GetLocation()).GetSafeNormal();
			if (SourceDirection.IsNearlyZero() || TargetDirection.IsNearlyZero())
			{
				continue;
			}

			// An elevation only bone keeps its own heading and takes over the slope of the source direction.
			FVector DesiredDirection = SourceDirection;
			const FVector TargetHeading = FVector(TargetDirection.X, TargetDirection.Y, 0.0).GetSafeNormal();
			if (ElevationOnlyBones.Contains(Alignment.TargetBone) && !TargetHeading.IsNearlyZero())
			{
				const double HorizontalLength = FMath::Sqrt(FMath::Max(0.0, 1.0 - FMath::Square(SourceDirection.Z)));
				DesiredDirection = TargetHeading * HorizontalLength + FVector::UpVector * SourceDirection.Z;
			}

			const FQuat WorldDelta = FQuat::FindBetweenNormals(TargetDirection, DesiredDirection);
			if (WorldDelta.IsIdentity(UE_KINDA_SMALL_NUMBER))
			{
				continue;
			}
			const FQuat GlobalRotation = TargetTransform.GetRotation();
			const FQuat ExistingOffset = Controller.GetRotationOffsetForRetargetPoseBone(
				Alignment.TargetBone, ERetargetSourceOrTarget::Target);
			const FQuat LocalOffset = ExistingOffset * GlobalRotation.Inverse() * WorldDelta * GlobalRotation;
			Controller.SetRotationOffsetForRetargetPoseBone(
				Alignment.TargetBone, LocalOffset.GetNormalized(), ERetargetSourceOrTarget::Target);

			DescendantBones.Reset();
			for (int32 BoneIndex = Alignment.TargetBoneIndex + 1; BoneIndex < TargetReferenceSkeleton.GetNum(); ++BoneIndex)
			{
				const FName BoneName = TargetReferenceSkeleton.GetBoneName(BoneIndex);
				if (TargetReferenceSkeleton.BoneIsChildOf(BoneIndex, Alignment.TargetBoneIndex) && !ExcludedBones.Contains(BoneName))
				{
					DescendantBones.Add(BoneName);
				}
			}
			if (!DescendantBones.IsEmpty())
			{
				Controller.AutoAlignBones(DescendantBones, ERetargetAutoAlignMethod::ChainToChain, ERetargetSourceOrTarget::Target);
			}
		}
	}

	void FAnimGenOfflineRetargetCache::AddReferencedObjects(FReferenceCollector& Collector)
	{
		for (TPair<FCacheKey, TSharedRef<FAnimGenOfflineRetargetPair>>& Entry : Pairs)
		{
			FAnimGenOfflineRetargetPair& Pair = Entry.Value.Get();
			Collector.AddReferencedObject(Pair.GenerationIKRig);
			Collector.AddReferencedObject(Pair.CharacterIKRig);
			Collector.AddReferencedObject(Pair.ForwardRetargeter);
			Collector.AddReferencedObject(Pair.ReverseRetargeter);
		}
	}

	FString FAnimGenOfflineRetargetCache::GetReferencerName() const
	{
		return TEXT("UE::AnimGenOffline::FAnimGenOfflineRetargetCache");
	}

	struct FAnimGenOfflineRetargetCache::FBuildState
	{
		enum class EStage : uint8
		{
			GenerationRig,
			CharacterRig,
			ReverseRetargeter,
			ForwardRetargeter
		};

		FAutoCharacterizeResults GenerationResults;
		FAutoCharacterizeResults CharacterResults;
		FIKRetargetPose AlignedGenerationPose;
		TArray<FAnimGenOfflineRetargetChainPatch> GenerationChainPatches;
		TArray<FAnimGenOfflineRetargetChainPatch> CharacterChainPatches;
		EStage Stage = EStage::GenerationRig;
	};

	const FAnimGenOfflineRetargetPair* FAnimGenOfflineRetargetCache::GetOrBuild(USkeletalMesh* GenerationMesh,
	                                                                            USkeletalMesh* CharacterMesh,
	                                                                            TConstArrayView<FAnimGenOfflineRetargetChainPatch> GenerationChainPatches)
	{
		bool bComplete = false;
		const FAnimGenOfflineRetargetPair* Pair = nullptr;
		while (!bComplete)
		{
			Pair = TickBuild(GenerationMesh, CharacterMesh, GenerationChainPatches, bComplete);
		}
		return Pair;
	}

	const FAnimGenOfflineRetargetPair* FAnimGenOfflineRetargetCache::TickBuild(
		USkeletalMesh* GenerationMesh,
		USkeletalMesh* CharacterMesh,
		TConstArrayView<FAnimGenOfflineRetargetChainPatch> GenerationChainPatches,
		bool& OutComplete)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_BuildCharacterRetargeters);
		check(IsInGameThread());
		OutComplete = true;
		if (!GenerationMesh || !CharacterMesh || !GenerationMesh->GetSkeleton() || !CharacterMesh->GetSkeleton())
		{
			return nullptr;
		}

		uint32 ChainPatchesHash = 0;
		for (const FAnimGenOfflineRetargetChainPatch& Patch : GenerationChainPatches)
		{
			ChainPatchesHash = HashCombineFast(ChainPatchesHash, GetTypeHash(Patch.ChainName));
			ChainPatchesHash = HashCombineFast(ChainPatchesHash, GetTypeHash(Patch.StartBoneName));
			ChainPatchesHash = HashCombineFast(ChainPatchesHash, GetTypeHash(Patch.EndBoneName));
			ChainPatchesHash = HashCombineFast(ChainPatchesHash, GetTypeHash(Patch.PoseAlignment));
			ChainPatchesHash = HashCombineFast(ChainPatchesHash, GetTypeHash(Patch.BoneMapping));
		}
		TConstArrayView<FAnimGenOfflineRetargetChainPatch> CharacterChainPatches;
		if (FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline"))
		{
			CharacterChainPatches = Module->GetRegistry().FindRetargetChainPatches(FSoftObjectPath(CharacterMesh));
		}
		// Character patches only add or re-span chains, so their pose alignment and bone mapping stay out of the key.
		uint32 CharacterChainPatchesHash = 0;
		for (const FAnimGenOfflineRetargetChainPatch& Patch : CharacterChainPatches)
		{
			CharacterChainPatchesHash = HashCombineFast(CharacterChainPatchesHash, GetTypeHash(Patch.ChainName));
			CharacterChainPatchesHash = HashCombineFast(CharacterChainPatchesHash, GetTypeHash(Patch.StartBoneName));
			CharacterChainPatchesHash = HashCombineFast(CharacterChainPatchesHash, GetTypeHash(Patch.EndBoneName));
		}
		const FCacheKey Key{GenerationMesh, CharacterMesh, ChainPatchesHash, CharacterChainPatchesHash};
		const TSharedRef<FAnimGenOfflineRetargetPair>* Existing = Pairs.Find(Key);
		if (!Existing)
		{
			Existing = &Pairs.Add(Key, MakeShared<FAnimGenOfflineRetargetPair>());
			TSharedRef<FBuildState> Build = MakeShared<FBuildState>();
			Build->GenerationChainPatches.Append(GenerationChainPatches.GetData(), GenerationChainPatches.Num());
			Build->CharacterChainPatches.Append(CharacterChainPatches.GetData(), CharacterChainPatches.Num());
			Builds.Add(Key, Build);
		}
		FAnimGenOfflineRetargetPair& Pair = Existing->Get();
		const TSharedPtr<FBuildState>* BuildEntry = Builds.Find(Key);
		FBuildState* Build = BuildEntry ? BuildEntry->Get() : nullptr;
		if (!Build)
		{
			return &Pair;
		}
		const auto Fail = [this, &Pair, &Key, &OutComplete](const FText& Error)
		{
			Pair.FailureReason = Error;
			Pair.ForwardRetargeter = nullptr;
			Pair.ReverseRetargeter = nullptr;
			Builds.Remove(Key);
			OutComplete = true;
			return &Pair;
		};
		OutComplete = false;
		switch (Build->Stage)
		{
		case FBuildState::EStage::GenerationRig:
			Pair.GenerationIKRig = BuildIKRig(GenerationMesh, TEXT("AnimGenOfflineGenerationIKRig"), Build->GenerationResults, Build->GenerationChainPatches);
			if (!Pair.GenerationIKRig)
			{
				return Fail(LOCTEXT("GenerationRigBuildFailed", "The automatic generation IK Rig could not be initialized."));
			}
			Build->Stage = FBuildState::EStage::CharacterRig;
			break;
		case FBuildState::EStage::CharacterRig:
		{
			Pair.CharacterIKRig = BuildIKRig(CharacterMesh, TEXT("AnimGenOfflineCharacterIKRig"), Build->CharacterResults, Build->CharacterChainPatches);
			UIKRigDefinition* GenerationRig = Pair.GenerationIKRig.Get();
			UIKRigDefinition* CharacterRig = Pair.CharacterIKRig.Get();
			const UIKRigController* GenerationController = GenerationRig ? UIKRigController::GetController(GenerationRig) : nullptr;
			if (!GenerationRig || !CharacterRig || !GenerationController)
			{
				return Fail(LOCTEXT("CharacterRigBuildFailed", "The automatic character IK Rig could not be initialized."));
			}
			ExpandGenerationFingerChainsForMissingCharacterMetacarpals(*GenerationController, *GenerationRig, *CharacterRig);
			Pair.GenerationTemplateName = Build->GenerationResults.BestTemplateName;
			Pair.CharacterTemplateName = Build->CharacterResults.BestTemplateName;
			if (!Build->GenerationResults.bUsedTemplate || !Build->CharacterResults.bUsedTemplate)
			{
				const USkeletalMesh* FailedMesh = Build->GenerationResults.bUsedTemplate ? CharacterMesh : GenerationMesh;
				const FAutoCharacterizeResults& FailedResults = Build->GenerationResults.bUsedTemplate ? Build->CharacterResults : Build->GenerationResults;
				return Fail(FText::Format(LOCTEXT("CharacterizationFailed",
					"No known skeleton template matched '{0}' (closest was '{1}' at {2}%). Select retargeter overrides in Retargeting Setup."),
					FText::FromName(FailedMesh->GetFName()), FText::FromName(FailedResults.BestTemplateName),
					FText::AsNumber(FMath::RoundToInt(FailedResults.BestPercentageOfTemplateScore * 100.0f))));
			}
			Build->Stage = FBuildState::EStage::ReverseRetargeter;
			break;
		}
		case FBuildState::EStage::ReverseRetargeter:
		{
			// Align only the generation skeleton so both directions share the same reference frame.
			FRetargeterBuildParams Params;
			Params.SourceIKRig = Pair.CharacterIKRig;
			Params.TargetIKRig = Pair.GenerationIKRig;
			Params.SourceResults = &Build->CharacterResults;
			Params.TargetResults = &Build->GenerationResults;
			Params.NameHint = TEXT("AnimGenOfflineReverseRetargeter");
			Params.bAlignTargetPose = true;
			Params.GenerationChainPatches = Build->GenerationChainPatches;
			Params.GenerationSide = ERetargetSourceOrTarget::Target;
			Pair.ReverseRetargeter = BuildRetargeter(Params, &Build->AlignedGenerationPose);
			if (!Pair.ReverseRetargeter)
			{
				return Fail(LOCTEXT("ReverseRetargeterBuildFailed", "The automatic reverse retargeter could not be created."));
			}
			Build->Stage = FBuildState::EStage::ForwardRetargeter;
			break;
		}
		case FBuildState::EStage::ForwardRetargeter:
		{
			FRetargeterBuildParams Params;
			Params.SourceIKRig = Pair.GenerationIKRig;
			Params.TargetIKRig = Pair.CharacterIKRig;
			Params.SourceResults = &Build->GenerationResults;
			Params.TargetResults = &Build->CharacterResults;
			Params.NameHint = TEXT("AnimGenOfflineForwardRetargeter");
			Params.SourcePose = &Build->AlignedGenerationPose;
			Params.GenerationChainPatches = Build->GenerationChainPatches;
			Params.GenerationSide = ERetargetSourceOrTarget::Source;
			Pair.ForwardRetargeter = BuildRetargeter(Params, nullptr);
			UIKRetargeter* Forward = Pair.ForwardRetargeter.Get();
			UIKRetargeter* Reverse = Pair.ReverseRetargeter.Get();
			const UIKRigDefinition* GenerationRig = Pair.GenerationIKRig.Get();
			const UIKRigDefinition* CharacterRig = Pair.CharacterIKRig.Get();
			if (!Forward || !Reverse || !GenerationRig || !CharacterRig)
			{
				return Fail(LOCTEXT("ForwardRetargeterBuildFailed", "The automatic forward retargeter could not be created."));
			}
			Pair.bIsValid = true;
			LogUncoveredTargetBones(*Reverse, *GenerationRig);
			LogUncoveredTargetBones(*Forward, *CharacterRig);
			UE_LOGF(LogAnimGenOffline, Log, "Auto-generated IK Retargeters between '%ls' (template '%ls') and '%ls' (template '%ls').",
				*GenerationMesh->GetName(), *Pair.GenerationTemplateName.ToString(), *CharacterMesh->GetName(), *Pair.CharacterTemplateName.ToString());
			Builds.Remove(Key);
			OutComplete = true;
			break;
		}
		default:
			return Fail(LOCTEXT("RetargetBuildStageInvalid", "Automatic retargeter construction could not continue."));
		}
		return &Pair;
	}

	void FAnimGenOfflineRetargetCache::Invalidate(const USkeletalMesh* Mesh)
	{
		const TObjectKey<USkeletalMesh> MeshKey(Mesh);
		for (auto EntryIterator = Pairs.CreateIterator(); EntryIterator; ++EntryIterator)
		{
			if (EntryIterator.Key().GenerationMesh == MeshKey || EntryIterator.Key().CharacterMesh == MeshKey)
			{
				Builds.Remove(EntryIterator.Key());
				EntryIterator.RemoveCurrent();
			}
		}
	}

	USkeletalMesh* GetCharacterSkeletalMesh(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer)
	{
		const USkeletalMeshComponent* MeshComponent =
			FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
		USkeletalMesh* CharacterMesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
		return (CharacterMesh && CharacterMesh->GetSkeleton()) ? CharacterMesh : nullptr;
	}

	USkeletalMesh* GetCharacterSkeletalMesh(UAnimGenOfflineGeneratorSection& Section)
	{
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		return Sequencer.IsValid() ? GetCharacterSkeletalMesh(Section, *Sequencer) : nullptr;
	}

	bool CanUseReferencePoseDirectly(const FReferenceSkeleton& Source, const FReferenceSkeleton& Target)
	{
		for (int32 BoneIndex = 0; BoneIndex < Source.GetNum(); ++BoneIndex)
		{
			const int32 TargetIndex = Target.FindBoneIndex(Source.GetBoneName(BoneIndex));
			if (TargetIndex == INDEX_NONE || !Source.GetRefBonePose()[BoneIndex].Equals(Target.GetRefBonePose()[TargetIndex], 0.0001f))
			{
				return false;
			}
			const int32 SourceParent = Source.GetParentIndex(BoneIndex);
			const int32 TargetParent = Target.GetParentIndex(TargetIndex);
			if ((SourceParent == INDEX_NONE) != (TargetParent == INDEX_NONE) ||
				(SourceParent != INDEX_NONE && Source.GetBoneName(SourceParent) != Target.GetBoneName(TargetParent)))
			{
				return false;
			}
		}
		return Source.GetNum() > 0;
	}

	bool ValidateRetargetMeshes(const UIKRetargeter& Retargeter, const USkeletalMesh& SourceMesh, const USkeletalMesh& TargetMesh, FText& OutError)
	{
		OutError = FText::GetEmpty();
		for (const ERetargetSourceOrTarget Direction : { ERetargetSourceOrTarget::Source, ERetargetSourceOrTarget::Target })
		{
			const UIKRigDefinition* Rig = Retargeter.GetIKRig(Direction);
			const USkeletalMesh& Mesh = Direction == ERetargetSourceOrTarget::Source ? SourceMesh : TargetMesh;
			const USkeletalMesh* PreviewMesh = Rig ? Rig->GetPreviewMesh() : nullptr;
			if (!Rig || !PreviewMesh || !Mesh.GetSkeleton() ||
				!FAnimGenOfflineEditorHelpers::AreSkeletonsCompatible(Mesh.GetSkeleton(), PreviewMesh->GetSkeleton()))
			{
				OutError = FText::Format(LOCTEXT("RetargetMeshDirection", "Retargeter '{0}' does not accept '{1}' on its {2} side. Select a retargeter for the generation and Main Mesh skeletons in that direction."),
					FText::FromName(Retargeter.GetFName()), FText::FromName(Mesh.GetFName()),
					Direction == ERetargetSourceOrTarget::Source ? LOCTEXT("SourceSide", "source") : LOCTEXT("TargetSide", "target"));
				return false;
			}
			const FReferenceSkeleton& Reference = Mesh.GetRefSkeleton();
			if (Reference.GetNum() == 0 || (!Rig->GetPelvis().IsNone() && Reference.FindBoneIndex(Rig->GetPelvis()) == INDEX_NONE))
			{
				OutError = FText::Format(LOCTEXT("MissingRetargetPelvis", "Mesh '{0}' is missing the IK Rig's pelvis or reference skeleton."), FText::FromName(Mesh.GetFName()));
				return false;
			}
			for (const FBoneChain& Chain : Rig->GetRetargetChains())
			{
				const int32 StartIndex = Reference.FindBoneIndex(Chain.StartBone.BoneName);
				int32 CurrentIndex = Reference.FindBoneIndex(Chain.EndBone.BoneName);
				while (CurrentIndex != INDEX_NONE && CurrentIndex != StartIndex)
				{
					CurrentIndex = Reference.GetParentIndex(CurrentIndex);
				}
				if (StartIndex == INDEX_NONE || CurrentIndex == INDEX_NONE)
				{
					OutError = FText::Format(LOCTEXT("MissingRetargetChain", "Mesh '{0}' does not contain the required hierarchy for IK chain '{1}'."),
						FText::FromName(Mesh.GetFName()), FText::FromName(Chain.ChainName));
					return false;
				}
			}
		}
		return true;
	}

	const FAnimGenOfflineRetargetPair* GetRetargetPairForSection(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer)
	{
		USkeletalMesh* GenerationMesh = FAnimGenOfflineEditorHelpers::GetGenerationSkeletalMesh(Section);
		if (!GenerationMesh)
		{
			// The generator works directly on the bound mesh, so there is nothing to bridge.
			return nullptr;
		}

		USkeletalMesh* CharacterMesh = GetCharacterSkeletalMesh(Section, Sequencer);
		if (!CharacterMesh || CharacterMesh == GenerationMesh)
		{
			return nullptr;
		}

		if (FAnimGenOfflineEditorHelpers::AreSkeletonsCompatible(CharacterMesh->GetSkeleton(), GenerationMesh->GetSkeleton()) &&
			(!Section.HasExplicitMainMesh() || CanUseReferencePoseDirectly(GenerationMesh->GetRefSkeleton(), CharacterMesh->GetRefSkeleton())))
		{
			return nullptr;
		}

		FAnimGenOfflineRetargetCache* Cache = FAnimGenOfflineModule::GetRetargetCache();
		if (!Cache)
		{
			return nullptr;
		}

		const UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		const TConstArrayView<FAnimGenOfflineRetargetChainPatch> ChainPatches =
			Generator ? Generator->GetRetargetChainPatches() : TConstArrayView<FAnimGenOfflineRetargetChainPatch>();
		return Cache->GetOrBuild(GenerationMesh, CharacterMesh, ChainPatches);
	}

	const FAnimGenOfflineRetargetPair* GetRetargetPairForSection(UAnimGenOfflineGeneratorSection& Section)
	{
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		return Sequencer.IsValid() ? GetRetargetPairForSection(Section, *Sequencer) : nullptr;
	}

	namespace
	{
		enum class ERetargetDirection : uint8
		{
			Forward,
			Reverse
		};

		// One direction of a section's retargeting: the section's own override when set, else the pair's
		// auto-generated retargeter. See ResolveForwardRetargeter for the full contract.
		UIKRetargeter* ResolveRetargeter(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer,
		                                 ERetargetDirection Direction, FText& OutError)
		{
			const bool bIsForward = Direction == ERetargetDirection::Forward;
			TSoftObjectPtr<UIKRetargeter>& OverridePath =
				bIsForward ? Section.GetRetargeter() : Section.GetReverseRetargeter();
			OutError = FText::GetEmpty();
			USkeletalMesh* GenerationMesh = FAnimGenOfflineEditorHelpers::GetGenerationSkeletalMesh(Section);
			USkeletalMesh* CharacterMesh = GetCharacterSkeletalMesh(Section, Sequencer);
			if (Section.HasExplicitMainMesh() && !CharacterMesh)
			{
				OutError = LOCTEXT("RetargetMissingMainMesh", "Main Mesh could not be resolved. Add the character again before generating animation.");
				return nullptr;
			}
			if (!OverridePath.IsNull())
			{
				UIKRetargeter* Override = OverridePath.LoadSynchronous();
				if (!Override)
				{
					OutError = LOCTEXT("MissingExplicitRetargeter", "The selected IK Retargeter could not be loaded.");
					return nullptr;
				}
				if (GenerationMesh && CharacterMesh && !ValidateRetargetMeshes(*Override,
					bIsForward ? *GenerationMesh : *CharacterMesh, bIsForward ? *CharacterMesh : *GenerationMesh, OutError))
				{
					return nullptr;
				}
				return Override;
			}

			const FAnimGenOfflineRetargetPair* Pair = GetRetargetPairForSection(Section, Sequencer);
			if (!Pair)
			{
				return nullptr;
			}

			if (!Pair->bIsValid)
			{
				OutError = Pair->FailureReason;
				return nullptr;
			}

			return bIsForward ? Pair->ForwardRetargeter : Pair->ReverseRetargeter;
		}
	}

	UIKRetargeter* ResolveForwardRetargeter(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, FText& OutError)
	{
		return ResolveRetargeter(Section, Sequencer, ERetargetDirection::Forward, OutError);
	}

	UIKRetargeter* ResolveForwardRetargeter(UAnimGenOfflineGeneratorSection& Section, FText& OutError)
	{
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		if (Sequencer.IsValid())
		{
			return ResolveForwardRetargeter(Section, *Sequencer, OutError);
		}

		// Without a sequencer no auto pair can be resolved, so only the section's own override applies.
		return Section.GetRetargeter().LoadSynchronous();
	}

	UIKRetargeter* ResolveReverseRetargeter(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, FText& OutError)
	{
		return ResolveRetargeter(Section, Sequencer, ERetargetDirection::Reverse, OutError);
	}

	bool ValidateRetargetProcessor(
		const UIKRetargeter& Retargeter,
		const USkeletalMesh& SourceMesh,
		const USkeletalMesh& TargetMesh,
		FText& OutError)
	{
		check(IsInGameThread());
		OutError = FText::GetEmpty();
		FRetargetProfile Profile;
		Profile.FillProfileWithAssetSettings(&Retargeter);
		FRetargetInitParameters Init;
		Init.SourceSkeletalMesh = &SourceMesh;
		Init.TargetSkeletalMesh = &TargetMesh;
		Init.RetargeterAsset = &Retargeter;
		Init.CustomProfile = &Profile;
		Init.bSuppressWarnings = true;
		FIKRetargetProcessor Processor;
		Processor.Initialize(Init);
		if (!Processor.IsInitialized())
		{
			OutError = FText::Format(LOCTEXT("RetargetProcessorInvalid", "Retargeter '{0}' could not initialize for '{1}' to '{2}'. Check its operation stack, IK solvers, and chain mappings."),
				FText::FromName(Retargeter.GetFName()), FText::FromName(SourceMesh.GetFName()), FText::FromName(TargetMesh.GetFName()));
			return false;
		}
		TSet<int32> RetargetedBones;
		RetargetedBones.Reserve(TargetMesh.GetRefSkeleton().GetNum());
		for (const FInstancedStruct& OperationStruct : Processor.GetRetargetOps())
		{
			const FIKRetargetOpBase* Operation = OperationStruct.GetPtr<FIKRetargetOpBase>();
			if (!Operation || !Operation->IsEnabled())
			{
				continue;
			}
			if (!Operation->IsInitialized())
			{
				OutError = FText::Format(LOCTEXT("RetargetOperationInvalid", "Retargeter '{0}' has an enabled operation that could not initialize. Check its operation stack, IK solvers, and chain mappings."), FText::FromName(Retargeter.GetFName()));
				return false;
			}
			Operation->CollectRetargetedBones(RetargetedBones);
		}
		if (RetargetedBones.IsEmpty())
		{
			OutError = FText::Format(LOCTEXT("RetargetProcessorNoMappedBones", "Retargeter '{0}' does not map any target bones. Check its operation stack and chain mappings."), FText::FromName(Retargeter.GetFName()));
			return false;
		}
		const FReferenceSkeleton& SourceBones = SourceMesh.GetRefSkeleton();
		TArray<FTransform> SourcePose = SourceBones.GetRefBonePose();
		for (int32 BoneIndex = 0; BoneIndex < SourcePose.Num(); ++BoneIndex)
		{
			const int32 ParentIndex = SourceBones.GetParentIndex(BoneIndex);
			if (ParentIndex != INDEX_NONE)
			{
				SourcePose[BoneIndex] *= SourcePose[ParentIndex];
			}
			SourcePose[BoneIndex].SetScale3D(FVector::OneVector);
			if (SourcePose[BoneIndex].ContainsNaN())
			{
				OutError = LOCTEXT("RetargetReferencePoseInvalid", "The source reference pose contains invalid bone transforms.");
				return false;
			}
		}
		Processor.OnPlaybackReset();
		Processor.ApplySourceScaleToPose(SourcePose);
		FRetargetRunParameters Run;
		Run.SourceGlobalPose = &SourcePose;
		Run.Profile = &Profile;
		const TArray<FTransform>& TargetPose = Processor.RunRetargeter(Run);
		if (TargetPose.Num() != TargetMesh.GetRefSkeleton().GetNum())
		{
			OutError = LOCTEXT("RetargetPoseIncomplete", "Retargeting the reference pose did not produce every target bone.");
			return false;
		}
		for (const FTransform& BoneTransform : TargetPose)
		{
			if (BoneTransform.ContainsNaN())
			{
				OutError = LOCTEXT("RetargetPoseInvalid", "Retargeting the reference pose produced invalid bone transforms.");
				return false;
			}
		}
		return true;
	}

	bool RetargetTargetPoseData(UIKRetargeter& Retargeter,
	                            const FAnimGenOfflineTargetPoseData& InData,
	                            FAnimGenOfflineTargetPoseData& OutData,
	                            USkeletalMesh* ActualSourceMesh,
	                            USkeletalMesh* ActualTargetMesh)
	{
		const UIKRigDefinition* SourceIKRig = Retargeter.GetIKRig(ERetargetSourceOrTarget::Source);
		const UIKRigDefinition* TargetIKRig = Retargeter.GetIKRig(ERetargetSourceOrTarget::Target);
		USkeletalMesh* SourceMesh = ActualSourceMesh ? ActualSourceMesh : (SourceIKRig ? SourceIKRig->GetPreviewMesh() : nullptr);
		USkeletalMesh* TargetMesh = ActualTargetMesh ? ActualTargetMesh : (TargetIKRig ? TargetIKRig->GetPreviewMesh() : nullptr);
		if (!SourceMesh || !TargetMesh)
		{
			LOG_ANIMGENOFFLINE(Error, TEXT("RetargetTargetPoseData() - Retargeter '%s' is missing a source or target mesh."),
				*Retargeter.GetName());
			return false;
		}

		FText ValidationError;
		if (!ValidateRetargetMeshes(Retargeter, *SourceMesh, *TargetMesh, ValidationError))
		{
			return false;
		}

		FRetargetProfile RetargetProfile;
		RetargetProfile.FillProfileWithAssetSettings(&Retargeter);

		FRetargetInitParameters InitParameters;
		InitParameters.SourceSkeletalMesh = SourceMesh;
		InitParameters.TargetSkeletalMesh = TargetMesh;
		InitParameters.RetargeterAsset = &Retargeter;
		InitParameters.CustomProfile = &RetargetProfile;
		InitParameters.bSuppressWarnings = false;

		FIKRetargetProcessor Processor;
		Processor.Initialize(InitParameters);
		if (!Processor.IsInitialized())
		{
			LOG_ANIMGENOFFLINE(Error, TEXT("RetargetTargetPoseData() - Failed to initialize retargeter '%s'."),
				*Retargeter.GetName());
			return false;
		}

		const FRetargetSkeleton& SourceRetargetSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Source);
		const FRetargetSkeleton& TargetRetargetSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);
		const TArray<FName>& SourceBoneNames = SourceRetargetSkeleton.BoneNames;
		const int32 NumSourceBones = SourceBoneNames.Num();
		const int32 NumTargetBones = TargetRetargetSkeleton.BoneNames.Num();
		const int32 NumInputBones = InData.BoneNames.Num();

		// The retarget skeleton's bone order does not have to match the captured order, so index by name.
		TMap<FName, int32> InputBoneNameToIndex;
		InputBoneNameToIndex.Reserve(NumInputBones);
		for (int32 BoneIndex = 0; BoneIndex < NumInputBones; ++BoneIndex)
		{
			InputBoneNameToIndex.Add(InData.BoneNames[BoneIndex], BoneIndex);
		}

		TArray<int32> SourceToInputBone;
		SourceToInputBone.SetNumUninitialized(NumSourceBones);
		for (int32 BoneIndex = 0; BoneIndex < NumSourceBones; ++BoneIndex)
		{
			const int32* InputIndex = InputBoneNameToIndex.Find(SourceBoneNames[BoneIndex]);
			SourceToInputBone[BoneIndex] = InputIndex ? *InputIndex : INDEX_NONE;
		}

		OutData.Reset();
		OutData.BoneNames = TargetRetargetSkeleton.BoneNames;
		OutData.TransformKeyframes = InData.TransformKeyframes;
		OutData.PendingRecaptureTicks = InData.PendingRecaptureTicks;
		OutData.PoseKeyframes.Reserve(InData.PoseKeyframes.Num());

		TArray<FTransform> SourceComponentPose;
		SourceComponentPose.SetNum(NumSourceBones);

		Processor.OnPlaybackReset();

		for (const FAnimGenOfflineTargetPoseKeyframe& InKeyframe : InData.PoseKeyframes)
		{
			// Drop a malformed keyframe rather than emit one, so downstream marshaling never mistakes a
			// zeroed origin pose for a real target.
			if (InKeyframe.BonePositions.Num() != NumInputBones || InKeyframe.BoneRotations.Num() != NumInputBones)
			{
				LOG_ANIMGENOFFLINE(Warning,
					TEXT("RetargetTargetPoseData() - Keyframe at frame %d has %d bones but %d names, skipping it."),
					InKeyframe.FrameIndex, InKeyframe.BonePositions.Num(), NumInputBones);
				continue;
			}

			FAnimGenOfflineTargetPoseKeyframe& OutKeyframe = OutData.PoseKeyframes.AddDefaulted_GetRef();
			OutKeyframe.KeyTick = InKeyframe.KeyTick;
			OutKeyframe.FrameIndex = InKeyframe.FrameIndex;
			OutKeyframe.ActorTransform = InKeyframe.ActorTransform;
			OutKeyframe.bHasActorTransform = InKeyframe.bHasActorTransform;
			OutKeyframe.bAnchorFromGeneratedMotion = InKeyframe.bAnchorFromGeneratedMotion;
			OutKeyframe.Effectors = InKeyframe.Effectors;
			OutKeyframe.bIsFullBodyTarget = InKeyframe.bIsFullBodyTarget;
			OutKeyframe.SourceKeyTicks = InKeyframe.SourceKeyTicks;
			OutKeyframe.BonePositions.SetNumUninitialized(NumTargetBones);
			OutKeyframe.BoneRotations.SetNumUninitialized(NumTargetBones);

			// The capture stored world space as ComponentSpaceBone * ActorTransform, so undoing the actor
			// transform recovers exactly the component space pose the retargeter expects.
			const FTransform WorldToComponent = InKeyframe.bHasActorTransform
				? InKeyframe.ActorTransform.Inverse()
				: FTransform::Identity;

			for (int32 BoneIndex = 0; BoneIndex < NumSourceBones; ++BoneIndex)
			{
				const int32 InputIndex = SourceToInputBone[BoneIndex];
				if (InputIndex == INDEX_NONE)
				{
					SourceComponentPose[BoneIndex] = FTransform::Identity;
					continue;
				}

				const FTransform WorldBoneTransform(FQuat(InKeyframe.BoneRotations[InputIndex]),
					FVector(InKeyframe.BonePositions[InputIndex]));
				SourceComponentPose[BoneIndex] = WorldBoneTransform * WorldToComponent;

				// The retargeter only handles rotation and translation, and a non-unit scale here throws off
				// the chain length measurements it derives its translation from.
				SourceComponentPose[BoneIndex].SetScale3D(FVector::OneVector);
			}

			Processor.ApplySourceScaleToPose(SourceComponentPose);

			FRetargetRunParameters RunParameters;
			RunParameters.SourceGlobalPose = &SourceComponentPose;
			RunParameters.Profile = &RetargetProfile;
			const TArray<FTransform>& TargetComponentPose = Processor.RunRetargeter(RunParameters);

			const FTransform ComponentToWorld = InKeyframe.bHasActorTransform
				? InKeyframe.ActorTransform
				: FTransform::Identity;

			const int32 NumRetargetedBones = FMath::Min(NumTargetBones, TargetComponentPose.Num());
			for (int32 BoneIndex = 0; BoneIndex < NumRetargetedBones; ++BoneIndex)
			{
				const FTransform WorldBoneTransform = TargetComponentPose[BoneIndex] * ComponentToWorld;
				OutKeyframe.BonePositions[BoneIndex] = FVector3f(WorldBoneTransform.GetLocation());
				OutKeyframe.BoneRotations[BoneIndex] = FQuat4f(WorldBoneTransform.GetRotation().GetNormalized());
			}
			for (int32 BoneIndex = NumRetargetedBones; BoneIndex < NumTargetBones; ++BoneIndex)
			{
				OutKeyframe.BonePositions[BoneIndex] = FVector3f::ZeroVector;
				OutKeyframe.BoneRotations[BoneIndex] = FQuat4f::Identity;
			}
		}

		return true;
	}

	namespace
	{
		// While the transform track mirrors the generated root motion, pivoting the marshal at the sampled actor transform lags
		// one generation behind. Predicts each keyframe's root from its marshaled hips and re-runs the reverse retarget there.
		void RerunReverseRetargetWithPredictedRootPivots(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer,
		                                                 UIKRetargeter& ReverseRetargeter,
		                                                 const FAnimGenOfflineTargetPoseData& CapturedData,
		                                                 FAnimGenOfflineTargetPoseData& InOutGenerationData)
		{
			const FAnimGenOfflineFrameData& FrameData = Section.GetFrameData();
			if (!FrameData.ShouldTrajectoryDriveActor() || !FrameData.IsValid())
			{
				return;
			}

			const UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
			const FName HipsBoneName = Generator ? Generator->GetEffectorBoneName(EAnimGenOfflineEffector::Hips) : NAME_None;
			if (HipsBoneName.IsNone())
			{
				return;
			}

			const int32 GenerationHipsIndex = InOutGenerationData.BoneNames.IndexOfByKey(HipsBoneName);
			const int32 FrameDataHipsIndex = FrameData.GetBoneNames().IndexOfByKey(HipsBoneName);
			const TArray<FTransform>& TrajectoryTransforms = FrameData.GetTrajectoryTransforms();
			if (GenerationHipsIndex == INDEX_NONE || FrameDataHipsIndex == INDEX_NONE ||
				TrajectoryTransforms.Num() != FrameData.GetNumFrames())
			{
				return;
			}

			// The heading calibration composes the hips world transform as HipsLocal * RootLocal * Trajectory,
			// which is only the world transform when the hips bone is a direct child of the frame data root.
			const int32 RootBoneIndex = FrameData.FindRootBoneIndex();
			USkeletalMesh* GenerationMesh = FAnimGenOfflineEditorHelpers::GetGenerationSkeletalMesh(Section);
			if (!GenerationMesh)
			{
				return;
			}
			const FReferenceSkeleton& GenerationRefSkeleton = GenerationMesh->GetRefSkeleton();
			const int32 RefHipsIndex = GenerationRefSkeleton.FindBoneIndex(HipsBoneName);
			const int32 RefHipsParentIndex = RefHipsIndex != INDEX_NONE ? GenerationRefSkeleton.GetParentIndex(RefHipsIndex) : INDEX_NONE;
			if (RefHipsParentIndex == INDEX_NONE ||
				GenerationRefSkeleton.GetBoneName(RefHipsParentIndex) != FrameData.GetBoneName(RootBoneIndex))
			{
				return;
			}

			// The marshal drops malformed keyframes, so the generation data can hold fewer entries than the
			// capture. Key ticks survive the marshal unchanged and pair the two reliably.
			TMap<int32, int32> KeyTickToGenerationIndex;
			KeyTickToGenerationIndex.Reserve(InOutGenerationData.PoseKeyframes.Num());
			for (int32 KeyframeIndex = 0; KeyframeIndex < InOutGenerationData.PoseKeyframes.Num(); ++KeyframeIndex)
			{
				KeyTickToGenerationIndex.Add(InOutGenerationData.PoseKeyframes[KeyframeIndex].KeyTick.Value, KeyframeIndex);
			}

			FAnimGenOfflineTargetPoseData PivotedData = CapturedData;
			const int32 MaxFrameIndex = FrameData.GetNumFrames() - 1;
			bool bAnyPivotOverridden = false;
			for (FAnimGenOfflineTargetPoseKeyframe& PivotKeyframe : PivotedData.PoseKeyframes)
			{
				const int32* GenerationIndex = KeyTickToGenerationIndex.Find(PivotKeyframe.KeyTick.Value);
				const FAnimGenOfflineTargetPoseKeyframe* GenerationKeyframe = GenerationIndex
					? &InOutGenerationData.PoseKeyframes[*GenerationIndex]
					: nullptr;
				if (!GenerationKeyframe || !GenerationKeyframe->BonePositions.IsValidIndex(GenerationHipsIndex) ||
					!GenerationKeyframe->BoneRotations.IsValidIndex(GenerationHipsIndex))
				{
					continue;
				}

				// Heading convention at this frame: the yaw the previous generation's root frame sits at relative to its hips.
				// The first marshal's pivot error only enters the hips estimate already scaled once, so the re-pivot is near exact.
				const int32 FrameIndex = FMath::Clamp(GenerationKeyframe->FrameIndex, 0, MaxFrameIndex);
				const FTransform PreviousHipsWorld = FrameData.GetTransformForBone(FrameIndex, FrameDataHipsIndex)
					* FrameData.GetTransformForBone(FrameIndex, RootBoneIndex)
					* TrajectoryTransforms[FrameIndex];
				const double HeadingOffsetYaw = FMath::FindDeltaAngleDegrees(
					TrajectoryTransforms[FrameIndex].Rotator().Yaw, PreviousHipsWorld.Rotator().Yaw);

				const FQuat TargetHipsRotation(GenerationKeyframe->BoneRotations[GenerationHipsIndex]);
				const FVector TargetHipsPosition(GenerationKeyframe->BonePositions[GenerationHipsIndex]);
				const double PredictedYaw = TargetHipsRotation.Rotator().Yaw - HeadingOffsetYaw;
				const FVector PredictedPosition(TargetHipsPosition.X, TargetHipsPosition.Y,
					TrajectoryTransforms[FrameIndex].GetTranslation().Z);

				PivotKeyframe.ActorTransform.SetRotation(FRotator(0.0, PredictedYaw, 0.0).Quaternion());
				PivotKeyframe.ActorTransform.SetTranslation(PredictedPosition);
				PivotKeyframe.bHasActorTransform = true;
				bAnyPivotOverridden = true;
			}

			if (!bAnyPivotOverridden)
			{
				return;
			}

			FAnimGenOfflineTargetPoseData RepivotedData;
			if (RetargetTargetPoseData(ReverseRetargeter, PivotedData, RepivotedData, GetCharacterSkeletalMesh(Section, Sequencer), GenerationMesh))
			{
				InOutGenerationData = MoveTemp(RepivotedData);
			}
		}
	}

	bool GetGenerationSpaceTargetPoseData(UAnimGenOfflineGeneratorSection& Section,
	                                      ISequencer& Sequencer,
	                                      FAnimGenOfflineTargetPoseData& OutData,
	                                      FText& OutError)
	{
		const FAnimGenOfflineTargetPoseData& CapturedData = Section.GetTargetPoseData();

		// Poses captured before a character mesh swap describe a skeleton that is no longer bound, and the
		// name matching below would leave nearly every bone at identity. Generate without them instead.
		USkeletalMesh* CharacterMesh = GetCharacterSkeletalMesh(Section, Sequencer);
		if (!CapturedData.PoseKeyframes.IsEmpty() && CharacterMesh &&
			!DoTargetPosesMatchCharacter(CapturedData, *CharacterMesh))
		{
			LOG_ANIMGENOFFLINE(Warning,
				TEXT("GetGenerationSpaceTargetPoseData() - The stored target poses were captured on a different skeleton than '%s', so they are left out of this generation. They are recaptured when the section is next selected."),
				*CharacterMesh->GetName());

			OutData.Reset();
			OutData.TransformKeyframes = CapturedData.TransformKeyframes;
			OutData.PendingRecaptureTicks = CapturedData.PendingRecaptureTicks;
			return true;
		}

		UIKRetargeter* ReverseRetargeter = ResolveReverseRetargeter(Section, Sequencer, OutError);
		if (!ReverseRetargeter)
		{
			if (!OutError.IsEmpty())
			{
				return false;
			}

			// Nothing to bridge, so the captured pose already speaks the model's skeleton.
			OutData = CapturedData;
			return true;
		}

		if (CapturedData.PoseKeyframes.IsEmpty())
		{
			OutData = CapturedData;
			return true;
		}

		if (!RetargetTargetPoseData(*ReverseRetargeter, CapturedData, OutData, CharacterMesh, FAnimGenOfflineEditorHelpers::GetGenerationSkeletalMesh(Section)))
		{
			OutError = FText::Format(LOCTEXT("ReverseRetargetFailed",
					"Failed to retarget the authored target poses onto the generation skeleton using '{0}'."),
				FText::FromName(ReverseRetargeter->GetFName()));
			return false;
		}

		RerunReverseRetargetWithPredictedRootPivots(Section, Sequencer, *ReverseRetargeter, CapturedData, OutData);

		return true;
	}

	FName ResolveCharacterBoneName(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, FName GenerationBoneName)
	{
		if (GenerationBoneName.IsNone())
		{
			return NAME_None;
		}

		const FAnimGenOfflineRetargetPair* Pair = GetCharacterBoneResolveContext(Section, Sequencer).Pair;
		if (!Pair)
		{
			// Nothing to translate through, so the generation name is already a character bone name. This
			// also covers the unsettled section, which is why callers must not cache without asking
			// CanResolveCharacterBoneNames first.
			return GenerationBoneName;
		}

		if (const FName* Cached = Pair->GenerationToCharacterBones.Find(GenerationBoneName))
		{
			return *Cached;
		}

		FName ResolvedName = NAME_None;
		const UIKRigDefinition* GenerationIKRig = Pair->GenerationIKRig;
		const UIKRigDefinition* CharacterIKRig = Pair->CharacterIKRig;
		if (GenerationIKRig && CharacterIKRig)
		{
			if (GenerationBoneName == GenerationIKRig->GetPelvis())
			{
				ResolvedName = CharacterIKRig->GetPelvis();
			}
			else if (GenerationBoneName == GenerationIKRig->GetRoot())
			{
				ResolvedName = CharacterIKRig->GetRoot();
			}
			else
			{
				// The FK chains op owns the mapping the whole retarget is built around, so read it there
				// rather than through the controller's deprecated whole-asset accessor.
				const UIKRetargeterController* ForwardController =
					UIKRetargeterController::GetController(Pair->ForwardRetargeter);
				const FIKRetargetFKChainsOp* FKChainsOp = ForwardController
					? ForwardController->GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>()
					: nullptr;
				const FRetargetChainMapping* ChainMapping = FKChainsOp ? &FKChainsOp->Settings.ChainMapping : nullptr;
				if (ChainMapping)
				{
					const FIKRigSkeleton& GenerationSkeleton = GenerationIKRig->GetSkeleton();

					// Prefer the chain that starts or ends on the bone, since an endpoint maps cleanly onto the
					// matching endpoint of the character chain. Interior bones only get a rough answer.
					EChainBoneRole BestRole = EChainBoneRole::NotInChain;
					FName BestChainName = NAME_None;
					TArray<FName> ChainBoneNames;
					ChainBoneNames.Reserve(16);
					for (const FBoneChain& Chain : GenerationIKRig->GetRetargetChains())
					{
						const EChainBoneRole Role =
							GetBoneRoleInChain(Chain, GenerationSkeleton, GenerationBoneName, ChainBoneNames);
						if (Role < BestRole)
						{
							BestRole = Role;
							BestChainName = Chain.ChainName;
						}
					}

					if (BestRole != EChainBoneRole::NotInChain)
					{
						const FName CharacterChainName =
							ChainMapping->GetChainMappedTo(BestChainName, ERetargetSourceOrTarget::Source);
						if (const FBoneChain* CharacterChain = CharacterIKRig->GetRetargetChainByName(CharacterChainName))
						{
							ResolvedName = BestRole == EChainBoneRole::Start
								? CharacterChain->StartBone.BoneName
								: CharacterChain->EndBone.BoneName;
						}
					}
				}
			}
		}

		if (ResolvedName.IsNone())
		{
			LOG_ANIMGENOFFLINE(Warning,
				TEXT("ResolveCharacterBoneName() - No mapped retarget chain contains generation bone '%s'."),
				*GenerationBoneName.ToString());
		}

		Pair->GenerationToCharacterBones.Add(GenerationBoneName, ResolvedName);
		return ResolvedName;
	}

	FName ResolveCharacterBoneName(UAnimGenOfflineGeneratorSection& Section, FName GenerationBoneName)
	{
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		return Sequencer.IsValid()
			? ResolveCharacterBoneName(Section, *Sequencer, GenerationBoneName)
			: GenerationBoneName;
	}

	bool CanResolveCharacterBoneNames(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer)
	{
		return GetCharacterBoneResolveContext(Section, Sequencer).bIsSettled;
	}

	bool CanResolveCharacterBoneNames(UAnimGenOfflineGeneratorSection& Section)
	{
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		return Sequencer.IsValid() && CanResolveCharacterBoneNames(Section, *Sequencer);
	}

	bool CreateAutoGeneratedRetargeterAssets(UAnimGenOfflineGeneratorSection& Section,
	                                         ISequencer& Sequencer,
	                                         const FString& PackagePath)
	{
		const FAnimGenOfflineRetargetPair* Pair = GetRetargetPairForSection(Section, Sequencer);
		if (!Pair || !Pair->bIsValid)
		{
			LOG_ANIMGENOFFLINE(Error,
				TEXT("CreateAutoGeneratedRetargeterAssets() - The section has no valid auto-generated retargeters to create assets from."));
			return false;
		}

		return CreateRetargeterAssetsFromPair(*Pair, Section, PackagePath);
	}

	bool CreateRetargeterAssetsFromPair(const FAnimGenOfflineRetargetPair& Pair, UAnimGenOfflineGeneratorSection& Section,
		const FString& PackagePath)
	{
		// Only write a direction the user has not already authored, so filling one direction never
		// clobbers an override assigned to the other. Both rigs are shared, so create them whenever either runs.
		const bool bCreateForward = Section.GetRetargeter().IsNull();
		const bool bCreateReverse = Section.GetReverseRetargeter().IsNull();
		if (!bCreateForward && !bCreateReverse)
		{
			return false;
		}

		// Every asset is created before the section is touched, so a creation that fails leaves the section as it was.
		UIKRigDefinition* CreatedGenerationIKRig = Cast<UIKRigDefinition>(
			DuplicateAssetIntoNewPackage(Pair.GenerationIKRig, TEXT("IK_AnimGenGeneration"), PackagePath));
		UIKRigDefinition* CreatedCharacterIKRig = Cast<UIKRigDefinition>(
			DuplicateAssetIntoNewPackage(Pair.CharacterIKRig, TEXT("IK_AnimGenCharacter"), PackagePath));
		UIKRetargeter* CreatedForwardRetargeter = bCreateForward
			? Cast<UIKRetargeter>(DuplicateAssetIntoNewPackage(Pair.ForwardRetargeter, TEXT("RTG_AnimGenToCharacter"), PackagePath)) : nullptr;
		UIKRetargeter* CreatedReverseRetargeter = bCreateReverse
			? Cast<UIKRetargeter>(DuplicateAssetIntoNewPackage(Pair.ReverseRetargeter, TEXT("RTG_AnimGenToGeneration"), PackagePath)) : nullptr;
		UObject* const CandidateAssets[] = {CreatedGenerationIKRig, CreatedCharacterIKRig, CreatedForwardRetargeter, CreatedReverseRetargeter};
		TArray<UObject*> CreatedAssets;
		CreatedAssets.Reserve(UE_ARRAY_COUNT(CandidateAssets));
		for (UObject* CandidateAsset : CandidateAssets)
		{
			if (CandidateAsset != nullptr)
			{
				CreatedAssets.Add(CandidateAsset);
			}
		}
		if (CreatedGenerationIKRig == nullptr || CreatedCharacterIKRig == nullptr
			|| (bCreateForward && CreatedForwardRetargeter == nullptr) || (bCreateReverse && CreatedReverseRetargeter == nullptr))
		{
			for (UObject* CreatedAsset : CreatedAssets)
			{
				if (CreatedAsset != nullptr)
				{
					DiscardCreatedAsset(*CreatedAsset);
				}
			}
			LOG_ANIMGENOFFLINE(Error,
				TEXT("CreateRetargeterAssetsFromPair() - A retarget asset could not be created under '%s'. The %d created before it were taken back and the section keeps its retargeters."),
				*PackagePath, CreatedAssets.Num());
			return false;
		}

		TArray<FAssetData> NewAssets;
		NewAssets.Reserve(CreatedAssets.Num());
		for (UObject* CreatedAsset : CreatedAssets)
		{
			NewAssets.Emplace(CreatedAsset);
		}

		Section.Modify();

		if (CreatedForwardRetargeter != nullptr)
		{
			// The duplicate still references the transient rigs, so repoint it at its created counterparts.
			if (const UIKRetargeterController* ForwardController = UIKRetargeterController::GetController(CreatedForwardRetargeter))
			{
				ForwardController->SetIKRig(ERetargetSourceOrTarget::Source, CreatedGenerationIKRig);
				ForwardController->SetIKRig(ERetargetSourceOrTarget::Target, CreatedCharacterIKRig);
			}
			Section.GetRetargeter() = CreatedForwardRetargeter;
		}

		if (CreatedReverseRetargeter != nullptr)
		{
			if (const UIKRetargeterController* ReverseController = UIKRetargeterController::GetController(CreatedReverseRetargeter))
			{
				ReverseController->SetIKRig(ERetargetSourceOrTarget::Source, CreatedCharacterIKRig);
				ReverseController->SetIKRig(ERetargetSourceOrTarget::Target, CreatedGenerationIKRig);
			}
			Section.GetReverseRetargeter() = CreatedReverseRetargeter;
		}

		const FContentBrowserModule& ContentBrowserModule =
			FModuleManager::Get().LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
		ContentBrowserModule.Get().SyncBrowserToAssets(NewAssets);

		return true;
	}
} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
