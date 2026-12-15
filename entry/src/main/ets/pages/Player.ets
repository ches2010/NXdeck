import { router, window } from '@kit.ArkUI';
import { common } from '@kit.AbilityKit';
import { NativeBridge } from '../service/NativeBridge';
import { LibraryStore } from '../service/LibraryStore';
import { DeckLog } from '../service/DeckLog';
import { EngineStats } from '../model/Engine';

@Entry
@Component
struct Player {
  @State titleId: string = '';
  @State engineId: string = '';
  @State running: boolean = false;
  @State message: string = '正在准备画面…';
  @State hud: string = '';
  @State showControls: boolean = true;
  private controller: XComponentController = new XComponentController();
  private hudTimer: number = -1;
  private hideTimer: number = -1;
  private restartTimer: number = -1;
  private lastW: number = 0;
  private lastH: number = 0;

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
    this.applyOrientation();
  }

  // Games are landscape: ask the window to rotate for the lifetime of this page.
  private async applyOrientation(): Promise<void> {
    try {
      const win = await window.getLastWindow(getContext(this));
      await win.setPreferredOrientation(window.Orientation.LANDSCAPE);
    } catch (e) {
      DeckLog.append(getContext(this) as common.UIAbilityContext,
        'orientation landscape failed ' + JSON.stringify(e));
    }
  }

  private restoreOrientation(): void {
    try {
      window.getLastWindow(getContext(this)).then((win: window.Window) => {
        win.setPreferredOrientation(window.Orientation.PORTRAIT);
      });
    } catch (e) {
      // leaving a page must never throw
    }
  }

  private startHud(): void {
    if (this.hudTimer !== -1) {
      return;
    }
    this.refreshHud();
    this.hudTimer = setInterval(() => { this.refreshHud(); }, 1000);
  }

  private stopHud(): void {
    if (this.hudTimer !== -1) {
      clearInterval(this.hudTimer);
      this.hudTimer = -1;
    }
    if (this.hideTimer !== -1) {
      clearTimeout(this.hideTimer);
      this.hideTimer = -1;
    }
    if (this.restartTimer !== -1) {
      clearTimeout(this.restartTimer);
      this.restartTimer = -1;
    }
  }

  private refreshHud(): void {
    try {
      const s = JSON.parse(NativeBridge.stats()) as EngineStats;
      const fps = s.fps !== undefined ? s.fps.toFixed(1) : '-';
      const p50 = s.p50 !== undefined ? s.p50.toFixed(1) : '-';
      const p99 = s.p99 !== undefined ? s.p99.toFixed(1) : '-';
      let mem = '-';
      if (s.rssKb !== undefined && s.rssKb > 0) {
        mem = (s.rssKb / 1024).toFixed(0) + ' MB';
      }
      this.hud = fps + ' fps · p50 ' + p50 + ' ms · p99 ' + p99 + ' ms · ' + mem;
    } catch (e) {
      this.hud = '';
    }
  }

  private scheduleHideControls(): void {
    if (this.hideTimer !== -1) {
      clearTimeout(this.hideTimer);
    }
    this.hideTimer = setTimeout(() => {
      this.showControls = false;
      this.hideTimer = -1;
    }, 3500);
  }

  startGame(): void {
    if (this.running) {
      return;
    }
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
        this.startHud();
        this.scheduleHideControls();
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

  // Rotation fires onAreaChange several times mid-animation; debounce so the
  // engine is rebuilt once, with the final geometry.
  private onArea(oldArea: Area, newArea: Area): void {
    const w = Number(newArea.width);
    const h = Number(newArea.height);
    if (w === this.lastW && h === this.lastH) {
      return;
    }
    this.lastW = w;
    this.lastH = h;
    if (!this.running) {
      return;
    }
    if (this.restartTimer !== -1) {
      clearTimeout(this.restartTimer);
    }
    this.restartTimer = setTimeout(() => {
      this.restartTimer = -1;
      this.stopGame();
      this.message = '正在重新适配画面…';
      this.startGame();
    }, 600);
  }

  stopGame(): void {
    if (this.running) {
      if (this.hud.length > 0) {
        try {
          const st = JSON.parse(NativeBridge.stats()) as EngineStats;
          if (st.frames !== undefined && st.frames > 0) {
            DeckLog.append(getContext(this) as common.UIAbilityContext, 'stats ' + this.hud);
          }
        } catch (e) {
          // stats are best-effort
        }
      }
      NativeBridge.stop();
      this.running = false;
    }
    this.stopHud();
    this.hud = '';
  }

  // Returning from background: the page stays in the stack, so aboutToAppear
  // does not run again -- re-request landscape and bring the session back.
  // Orientation is restored only when the page really goes away.
  onPageShow(): void {
    this.applyOrientation();
    if (!this.running) {
      this.startGame();
    }
  }

  onPageHide(): void {
    this.stopGame();
  }

  aboutToDisappear(): void {
    this.stopGame();
    this.restoreOrientation();
  }

  build() {
    Stack() {
      XComponent({ id: 'nxdeck_surface', type: XComponentType.SURFACE, controller: this.controller })
        .onLoad(() => { this.startGame(); })
        .onAreaChange((oldArea: Area, newArea: Area) => { this.onArea(oldArea, newArea); })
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

      if (this.hud.length > 0 && this.showControls) {
        Row() {
          Text(this.hud)
            .fontSize(11).fontColor('#D7E4F5')
            .padding({ left: 10, right: 10, top: 6, bottom: 6 })
            .borderRadius(8)
            .backgroundColor('#66000000')
        }
        .width('100%')
        .justifyContent(FlexAlign.End)
        .padding({ right: 16, top: 12 })
        .hitTestBehavior(HitTestMode.Transparent)
      }

      if (this.showControls) {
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
    }
    .width('100%').height('100%')
    .backgroundColor(Color.Black)
    .onClick(() => { this.showControls = !this.showControls; })
  }
}
