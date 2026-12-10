// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"

namespace UE::ProvenanceC2PA::C2paContextUtils
{
/**
 * Creates the context every C2PA call in this plugin should be made through.
 *
 * Carries settings only, never a signer: signing credentials are read from the user's settings per export, so a
 * context holding one would go stale the moment those settings changed.
 *
 * @return The context, or null on failure with the reason already logged. Free it with c2pa_free.
 */
C2paFFI::C2paContext* CreateContext();

/**
 * Creates a context for reading a working store archive back, which CreateContext's cannot do.
 *
 * An archive is bound to an empty asset and signed with a generated self-signed certificate, so verifying it on read fails the read
 * itself. Verification stays on everywhere else: it is what tells us whether an imported file's manifest can be trusted.
 *
 * @return The context, or null on failure with the reason already logged. Free it with c2pa_free.
 */
C2paFFI::C2paContext* CreateWorkingStoreReadContext();

/**
 * Creates a context that can sign, for the calls that take their signer from the context rather than as an argument.
 *
 * Verification is off, for the same reason CreateWorkingStoreReadContext turns it off: this context is the one that reads
 * a working store archive back in order to sign what it holds.
 *
 * @param InSigner Handed over to the context, which takes ownership of it on every path including failure, so the caller
 * must not free it. @see SigningUtils::CreateSigner
 * @return The context, or null on failure with the reason already logged. Free it with c2pa_free.
 */
C2paFFI::C2paContext* CreateSigningContext(C2paFFI::FC2paSigner* InSigner);
}

#endif // WITH_C2PA
