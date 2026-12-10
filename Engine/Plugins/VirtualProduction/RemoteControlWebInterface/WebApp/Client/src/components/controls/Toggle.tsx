// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import React from 'react';


type Props = {
  value?: boolean | number;
  onChange?: (value: boolean | number) => void;
};

export class Toggle extends React.Component<Props> {

  onClick = () => {
    const { value, onChange } = this.props;
    onChange?.(!value);
  }

  render() {
    const { value } = this.props;

    let className = 'toggle ';
    if (value)
      className += 'checked ';

    return (
      <div className={className} onClick={this.onClick}>
        <div className="switch" />
      </div>
    );
  }
}
