// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::MultiUserClient::Replication
{
	enum class EChangeUploadability
	{
		/** Can click the upload button */
		Ready,

		/** A previous upload operation is in progress */
		InProgress,

		/** Changing is generally not available, e.g. remote client does not allow changes. */
		NotAvailable
	};

	inline bool CanEverSubmit(EChangeUploadability Uploadability)
	{
		return Uploadability != EChangeUploadability::NotAvailable;
	}
}