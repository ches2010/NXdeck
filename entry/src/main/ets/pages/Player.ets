import { router } from '@kit.ArkUI';
import { common } from '@kit.AbilityKit';
import { NativeBridge } from '../service/NativeBridge';
import { LibraryStore } from '../service/LibraryStore';
import { DeckLog } from '../service/DeckLog';

@Entry
@Component
struct Player {
  @State titleId: string = '';
  @State engineId: string = '';
  @State running: boolean = false;
  @State message: string = '正在准备画面…';
  private controller: XComponentController = new XComponentController();

  aboutToAppear(): void {
    const params = router.getParams() as Record<string, string>;
    if (params !== null && params !== undefined && params.titleId !== undefined) {
      this.titleId = params.titleId;
      if (params.engineId !== undefined) {
        this.engineId = params.engineId;
      }
      const ctx = getContext(this) as common.UIAbilityContext;
      NativeBridge.setRoots(ctx.filesDir, ctx.cacheDir);
    }
  }

  startGame(): void {
    if (this.titleId.length === 0) {
      this.message = '缺少游戏标识';
      return;
    }
    try {
      const surfaceId = this.controller.getXComponentSurfaceId();
      const code = NativeBridge.start(this.titleId, surfaceId, this.engineId);
      DeckLog.append(getContext(this) as common.UIAbilityContext,
        'launch ' + this.titleId + ' engine=' + this.engineId + ' code=' + code);
      if (code === 0) {
        this.running = true;
        this.message = '';
        LibraryStore.get().touch(this.titleId);
      } else if (code === -2) {
        this.message = '未检测到兼容层引擎（libS2AEngine.so）';
      } else if (code === -3) {
        this.message = '无法获取画面窗口';
      } else if (code === -5) {
        this.message = '没有匹配 engine=' + this.engineId + ' 的引擎';
      } else if (code === -4) {
        this.message = '引擎图形初始化失败（导出诊断看 vk 段）';
      } else {
        this.message = '启动失败（' + code + '）';
      }
    } catch (e) {
      this.message = '启动异常：' + JSON.stringify(e);
    }
  }

  stopGame(): void {
    if (this.running) {
      NativeBridge.stop();
      this.running = false;
    }
  }

  onPageHide(): void {
    this.stopGame();
  }

  aboutToDisappear(): void {
    this.stopGame();
  }

  build() {
    Stack() {
      XComponent({ id: 'nxdeck_surface', type: XComponentType.SURFACE, controller: this.controller })
        .onLoad(() => { this.startGame(); })
        .width('100%')
        .height('100%')

      if (this.message.length > 0) {
        Column() {
          Text(this.message)
            .fontSize(14).fontColor('#FFFFFF')
            .padding(14).borderRadius(12)
            .backgroundColor('#80000000')
        }
        .width('100%')
        .alignItems(HorizontalAlign.Center)
      }

      Row() {
        Button('返回')
          .backgroundColor('#66000000')
          .onClick(() => {
            this.stopGame();
            router.back();
          })
      }
      .width('100%')
      .padding({ left: 16, top: 12 })
      .alignItems(VerticalAlign.Top)
    }
    .width('100%').height('100%')
    .backgroundColor(Color.Black)
  }
}
