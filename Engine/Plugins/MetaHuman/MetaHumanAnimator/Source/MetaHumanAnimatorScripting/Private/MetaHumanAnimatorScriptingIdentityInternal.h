// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "MetaHumanAnimatorScriptingIdentityTypes.h"

enum class EIdentityErrorCode : uint8;
class UMetaHumanIdentityFace;

class UMetaHumanIdentity;

/**
 * Helpers shared by the identity verbs and by the identity async results.
 *
 * These cross a translation unit boundary because UMetaHumanIdentityRigAsyncResult settles from the AutoRig service
 * reply and has to report that outcome exactly as the verbs do. Every other helper in this namespace stays file-local
 * to whichever translation unit uses it.
 */
namespace UE::MetaHumanAnimatorScripting::Private
{

/**
 * Compose the single classified error string returned to the model.
 * The framework suppresses a result's value once an error is set, so the error string has to carry the whole failure
 * story: the stable bracketed label, the condition that failed, and the action that recovers from it.
 */
FString MakeIdentityError(const TCHAR* InLabel, const FString& InCondition, const FString& InRecovery);

/**
 * Recompute the whole gate ledger from the asset.
 * Nothing here is read from stored workflow state, so an identity partially built by the editor UI or by an earlier
 * session produces the same ledger as one built entirely through these verbs.
 */
TArray<FMetaHumanIdentityGate> BuildGateLedger(UMetaHumanIdentity* InIdentity);

/** Populate the shared mutation payload for a successful operation. */
FMetaHumanIdentityMutationResult MakeMutationResult(UMetaHumanIdentity* InIdentity, const FString& InAssetPath);

/** Stable caller-facing name for an identity error code: the reflected enum name, not the engine's localized message. */
FString GetIdentityErrorCodeName(EIdentityErrorCode InErrorCode);

/** True when an identity error code means the step actually failed, rather than completed with a warning-only code. */
bool IsIdentityStepFailure(EIdentityErrorCode InErrorCode);

/** Warning text for a step that completed with a non-fatal code, or empty when the code is clean. */
FString MakeIdentityStepWarning(const FString& InStepDescription, EIdentityErrorCode InErrorCode);

/** Why the teeth of InFace cannot be fitted, naming the first missing precondition, and the call that adds it. */
void GetCannotFitTeethReason(const UMetaHumanIdentityFace* InFace, FString& OutCondition, FString& OutRecovery);

}
