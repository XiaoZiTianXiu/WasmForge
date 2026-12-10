// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import React from 'react';
import { Backend } from './Backend';
import { projectStore } from './ProjectStore';
import { issueStore } from './IssueStore';

const backend = new Backend();
export default backend;

const backendContext = React.createContext({
  projectStore: projectStore,
  issueStore: issueStore  
});

export const useBackend = () => React.useContext(backendContext);
