// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import React from 'react'
import ReactDOM from 'react-dom/client'
import App from './App.tsx'
import './index.css'
import { configure } from 'mobx';

// configure mobx
configure({
   reactionRequiresObservable: true,
   enforceActions: "observed"
});

ReactDOM.createRoot(document.getElementById('root')!).render(<App />);

