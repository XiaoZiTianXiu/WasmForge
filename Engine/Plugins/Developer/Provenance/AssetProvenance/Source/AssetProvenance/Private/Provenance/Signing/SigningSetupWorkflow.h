// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Provenance/Signing/ISigningSetupWorkflow.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance
{
class IProvenanceStandardSigningSetup;

/**
 * Decides when to set up default signing for a standard and runs the setup the standard registered.
 * Used by the proxy standards and data right before they sign.
 */
class FSigningSetupWorkflow : public ISigningSetupWorkflow, public FNoncopyable
{
public:

	FSigningSetupWorkflow();

	//~ Begin ISigningSetupWorkflow Interface
	virtual FOnDefaultSigningSetUp& OnDefaultSigningSetUp() override { return OnDefaultSigningSetUpDelegate; }
	virtual bool IsAutoSetUpDisabledUnattended() const override;
	virtual bool IsAutoSetUpSuspended() const override { return SuspendCount > 0; }
	//~ End ISigningSetupWorkflow Interface

	/**
	 * Sets up signing for InStandardIdentifier if needed. @see EnsureSigningSetUp
	 *
	 * @return Whether signing can go ahead, as the standard's setup reports it. True if the standard registered no setup.
	 */
	bool PrepareSigning(FName InStandardIdentifier);

	/**
	 * Sets up signing for InStandardIdentifier unless it is suspended, turned off, already attempted, or already set up.
	 * Ensures and does nothing off the game thread.
	 */
	void EnsureSigningSetUp(FName InStandardIdentifier);

	/** Ensures and does nothing if a setup is already registered under InStandardIdentifier. */
	void RegisterStandardSetup(FName InStandardIdentifier, const TSharedRef<IProvenanceStandardSigningSetup>& InSetup);

	/** Does nothing if no setup is registered under InStandardIdentifier, as for a standard that registered none. */
	void UnregisterStandardSetup(FName InStandardIdentifier);

private:

	/** Logs that nothing will sign because setup is off in this unattended session and InSetup cannot sign. Checks once per standard. */
	void WarnOnceIfUnattendedCannotSign(FName InStandardIdentifier, const IProvenanceStandardSigningSetup& InSetup);

	/** Keyed by standard identifier. Standards without an entry are never set up. */
	TMap<FName, TSharedRef<IProvenanceStandardSigningSetup>> StandardSetups;

	/**
	 * Standards whose setup succeeded or failed this session. Not attempted again unless RetryEverySign is on.
	 * A setup that found signing already set up is not remembered.
	 */
	TSet<FName> AttemptedStandards;

	/** Standards WarnOnceIfUnattendedCannotSign already checked this session, whether or not it warned. */
	TSet<FName> UnattendedCheckedStandards;

	/** Setup is skipped while above zero. Counts live FScopedAutoSigningSetUpSuspensions. */
	int32 SuspendCount = 0;

	/**
	 * Whether this session has nobody at the keyboard: a commandlet, or a run with -unattended. Read from the command line
	 * rather than FApp::IsUnattended, which is also true while an automation test runs. AssetProvenance.SigningAutoSetup.AllowUnattended
	 * lets setup run anyway.
	 */
	const bool bIsUnattendedSession;

	/** Broadcast after each setup attempt, with its result. */
	FOnDefaultSigningSetUp OnDefaultSigningSetUpDelegate;

	//~ Begin ISigningSetupWorkflow Interface
	virtual void SuspendAutoSetUp() override;
	virtual void ResumeAutoSetUp() override;
	//~ End ISigningSetupWorkflow Interface
};
}
