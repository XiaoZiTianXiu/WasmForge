// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/CoreMiscDefines.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class ITransaction;
class UDisplayClusterConfigurationCluster;
class UObject;

namespace UE::DisplayClusterConfiguratorClusterUtils
{
	namespace Private
	{
		struct FIdentitySnapshot;
	}

	/**
	 * [UE-395294] Keeps cluster node and viewport identity intact across undo and redo of a configurator operation.
	 *
	 * Config objects under the nDisplay Blueprint CDO are recorded by the transaction buffer by name path, so undo and redo
	 * do not restore their outer or name, and map values are resolved again by name. Once an operation has moved an object
	 * to the transient package or replaced it, that leaves Key -> nullptr entries, records applied to the wrong object and,
	 * eventually, duplicate object names.
	 *
	 * While in scope, this stores two custom changes in the current transaction: one before the operation's own records,
	 * which runs last on undo, and one after them, which runs last on redo. Each brings the tracked cluster nodes and viewports
	 * back alive in their recorded outer, name and transient state, and sets the Nodes and Viewports maps as they were.
	 * The undo change also moves the objects the operation created out of the cluster, so that they neither hold a name nor
	 * catch records of earlier transactions that find their objects by name.
	 *
	 * One tracker per cluster and transaction stores records. A tracker constructed while another one is in scope for the
	 * same cluster and transaction stores nothing, so an operation that calls several tracked functions, such as RemoveHost
	 * or Paste, can wrap them in one tracker and keep two snapshots of the cluster in its undo entry rather than two per
	 * call. That is safe because the outer snapshots hold every object that is in the cluster at the start and at the end,
	 * and objects that come and go in between are never part of a state that undo or redo can reach.
	 *
	 * Does nothing outside a transaction, or for a cluster that is not under a class default object. The configurator only
	 * edits the CDO's cluster; level and preview instances are rebuilt from it.
	 */
	class FScopedClusterIdentityTracker
	{
	public:
		explicit FScopedClusterIdentityTracker(UDisplayClusterConfigurationCluster* InCluster);
		~FScopedClusterIdentityTracker();

		UE_NONCOPYABLE(FScopedClusterIdentityTracker);

	private:
		/**
		 * The transaction the records were stored in. Null when this tracker stores nothing: no transaction, a cluster that
		 * is not under a class default object, or a tracker already in scope for the same cluster and transaction.
		 */
		ITransaction* Transaction = nullptr;

		/** The tracked cluster. */
		TWeakObjectPtr<UDisplayClusterConfigurationCluster> Cluster;

		/** Transient object the two records are anchored on, one per tracker. The records keep it alive. */
		TWeakObjectPtr<UObject> Anchor;

		/** State before the operation. Shared with the undo change, so the destructor can add the objects the operation created. */
		TSharedPtr<Private::FIdentitySnapshot> Before;
	};
}
