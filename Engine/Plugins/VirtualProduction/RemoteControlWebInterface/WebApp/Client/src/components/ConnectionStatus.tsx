// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import React from 'react';
import { ReactComponent as Logo } from '../assets/ue_logo.svg';


export class ConnectionStatus extends React.Component {
  render() {
    return (
      <div className="fullscreen">
        <div className="app-icon">
          <Logo className="logo" />
        </div>
        <div>Connecting to Remote Control API...</div>
     </div>
    );
  }
};