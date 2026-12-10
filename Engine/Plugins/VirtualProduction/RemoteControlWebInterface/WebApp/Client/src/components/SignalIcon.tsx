// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import React from 'react';
import { ConnectionSignal } from 'src/shared';


type Props = {
  signal: ConnectionSignal;
}

export class SignalIcon extends React.Component<Props> {
  render() {
    const { signal } = this.props;
    if (signal === ConnectionSignal.Good)
      return null;

    return (
      <div className={`signal-icon ${signal.toLowerCase()}`}>
        <span className="bar-1"></span>
        <span className="bar-2"></span>
        <span className="bar-3"></span>
        <span className="bar-4"></span>
      </div>
    );
  }
};