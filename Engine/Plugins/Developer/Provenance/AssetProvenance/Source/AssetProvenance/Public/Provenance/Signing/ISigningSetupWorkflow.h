// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Signing/DefaultSigningSetUpEvent.h"

namespace UE::AssetProvenance
{
class FScopedAutoSigningSetUpSuspension;

/**
 * Controls and reports automatic signing setup.
 *
 * Setup runs once per standard per session, right before data created by a standard from IAssetProvenanceModule signs.
 * It is skipped while suspended, when nobody is there to be told, and when turned off by console variable.
 */
class ISigningSetupWorkflow
{
public:

	/** Broadcast after each setup attempt, with its result. */
	virtual FOnDefaultSigningSetUp& OnDefaultSigningSetUp() = 0;

	/**
	 * @return Whether automatic setup is off because nobody is there to be told that credentials were generated: in
	 * commandlets and unattended runs, except while an automation test runs or when the session's starter allows it with
	 * AssetProvenance.SigningAutoSetup.AllowUnattended.
	 */
	virtual bool IsAutoSetUpDisabledUnattended() const = 0;

	/**
	 * @return Whether an FScopedAutoSigningSetUpSuspension is alive.
	 * Does not include IsAutoSetUpDisabledUnattended.
	 */
	virtual bool IsAutoSetUpSuspended() const = 0;

	virtual ~ISigningSetupWorkflow() = default;

protected:

	/** Use FScopedAutoSigningSetUpSuspension, which pairs it with ResumeAutoSetUp. */
	virtual void SuspendAutoSetUp() = 0;
	virtual void ResumeAutoSetUp() = 0;

	friend FScopedAutoSigningSetUpSuspension;
};
}
