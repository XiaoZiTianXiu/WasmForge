// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "HAL/Platform.h"
#include "Provenance/Data/Embed/HostFileInfo.h"
#include "Provenance/Errors/SignAndEmbedError.h"
#include "Templates/Function.h"
#include "Templates/ValueOrError.h"

class IFileHandle;

namespace UE::AssetProvenance
{
/**
 * Stores provenance data inside the very file that data describes.
 *
 * Passed to IDataProvenance::SignAndEmbedCustom, which is what lets a standard bind a manifest to a file it is
 * itself stored in without knowing what kind of file that is or where in it the data goes. An implementation knows the
 * file format and nothing about provenance; the standard knows provenance and nothing about the file.
 *
 * The calls come in one order and only one: reserve, then patch. Reserving may repeat. Abandoning is valid at any point.
 */
class IProvenanceEmbedder
{
public:

	/**
	 * Sets aside room for the provenance data inside the host file and writes the host file out.
	 *
	 * Must leave the host in its final layout: everything the binding is about to be computed over has to be on disk,
	 * because the offsets in the returned regions are what the signed data records.
	 *
	 * Reserving and locating the regions are one call on purpose. The reservation is what forces the write, and the write
	 * is what makes the offsets knowable, so splitting the two only creates a way for them to disagree.
	 *
	 * May be called again while a reservation is outstanding, which replaces it: the caller cannot know how much room it
	 * needs until it has signed against a layout, and signing needs a layout to exist. What AbandonReservation restores
	 * is the host as it was before the *first* reservation, however many replaced it since.
	 *
	 * @param InRequestedSize How many bytes of provenance data there will be. **How much of the host to set aside for them
	 * is the embedder's own decision**, and FHostFileInfo::ReservedSize may legitimately come back smaller or larger: one
	 * storing the data inside the asset needs at least this much, while one storing it elsewhere and keeping a reference
	 * to it needs only room for the reference, whatever this says.
	 * @return The host file, or which error to report. The reason for a failure is already logged. A failed first
	 * reservation leaves nothing behind to abandon.
	 */
	virtual TValueOrError<FHostFileInfo, FSignAndEmbedError> ReserveProvenanceData(uint64 InRequestedSize) = 0;

	/**
	 * Writes InProvenanceData into the host, wherever this host's format keeps it, and repairs whatever that write breaks.
	 *
	 * Knowing where the data goes is the whole job of an embedder: the region ReserveProvenanceData set aside, or
	 * somewhere else entirely with a reference to it in that region. Either is fine, so long as loading the asset gets
	 * the data back, and so long as the bytes that changed in the host are the ones the reservation excluded from the
	 * binding.
	 *
	 * @param InProvenanceData What IDataProvenance::Save produced. No larger than the size the reservation was asked
	 * for, which is the one promise the caller makes: an embedder that sized itself against that figure can rely on it.
	 * @param InIsPatchAcceptable Called once with the patched host open for reading, before the host starts serving it.
	 * Returning false discards the patch, leaving the asset as it was before the reservation. Going back to the file
	 * rather than being handed the bytes is the point: a check fed from the writer's own buffer would pass whether or not
	 * the file agrees with it.
	 * @return Whether the host now serves InProvenanceData. False where the patch failed or the check refused it, in
	 * both cases with nothing left behind. The reason for a failure is already logged. A refusal is taken at face value
	 * and not retried, so an embedder wanting a different reservation has to say so before this point.
	 */
	virtual bool PatchProvenanceData(
		TConstArrayView<uint8> InProvenanceData, TFunctionRef<bool(IFileHandle&)> InIsPatchAcceptable
		) = 0;

	/**
	 * Discards an outstanding reservation, putting the asset back as it was before the first one.
	 *
	 * A reservation is laid out before anything can know whether signing will succeed, so an attempt that gives up part
	 * way through has to say so. Nothing has reached the host by that point: PatchProvenanceData is what puts it there,
	 * and only once its check has accepted.
	 */
	virtual void AbandonReservation() = 0;

	virtual ~IProvenanceEmbedder() = default;
};
}
