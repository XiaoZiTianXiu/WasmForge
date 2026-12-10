// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Cluster/Failover/IDisplayClusterFailoverNodeController.h"
#include "DisplayClusterConfigurationTypes_Enums.h"

class IDisplayClusterClusterNodeController;
struct FDisplayClusterSessionInfo;


/**
 * Base failover node controller class
 */
class FDisplayClusterFailoverNodeCtrlBase
	: public IDisplayClusterFailoverNodeController
{
public:

	FDisplayClusterFailoverNodeCtrlBase(TSharedRef<IDisplayClusterClusterNodeController>& InNodeController);

protected:

	/** Access to the active node controller */
	const TSharedRef<IDisplayClusterClusterNodeController>& GetNodeController() const
	{
		return NodeController;
	}

private:

	/** Active node controller */
	TSharedRef<IDisplayClusterClusterNodeController> NodeController;
};
