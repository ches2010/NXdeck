import { AbilityConstant, UIAbility, Want } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { LibraryStore } from '../service/LibraryStore';
import { NativeBridge } from '../service/NativeBridge';

const TAG: string = 'NXDeck';

export default class EntryAbility extends UIAbility {
  onCreate(want: Want, launchParam: AbilityConstant.LaunchParam): void {
    LibraryStore.get().init(this.context);
    NativeBridge.setRoots(this.context.filesDir, this.context.cacheDir);
    hilog.info(0x0000, TAG, 'NXDeck created');
  }

  onWindowStageCreate(windowStage: window.WindowStage): void {
    windowStage.loadContent('pages/Index', (err) => {
      if (err.code) {
        hilog.error(0x0000, TAG, 'loadContent failed: %{public}s', JSON.stringify(err));
      }
    });
  }

  onDestroy(): void {
    hilog.info(0x0000, TAG, 'NXDeck destroyed');
  }
}
