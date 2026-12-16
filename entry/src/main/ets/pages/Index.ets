import { router } from '@kit.ArkUI';
import { common } from '@kit.AbilityKit';
import { picker } from '@kit.CoreFileKit';
import fs from '@ohos.file.fs';
import { DeckLog } from '../service/DeckLog';
import { LibraryStore } from '../service/LibraryStore';
import { SaveStore } from '../service/SaveStore';
import { PackInstaller, InstallResult } from '../service/PackInstaller';
import { NativeBridge } from '../service/NativeBridge';
import { GameRecord } from '../model/Game';
import { EngineInfo, EngineEntry } from '../model/Engine';

function formatSize(bytes: number): string {
  if (bytes >= 1073741824) {
    return (bytes / 1073741824).toFixed(1) + ' GB';
  }
  if (bytes >= 1048576) {
    return (bytes / 1048576).toFixed(1) + ' MB';
  }
  return bytes + ' KB';
}

@Entry
@Component
struct Index {
  @State games: GameRecord[] = [];
  @State curTab: number = 0;
  @State logText: string = '';
  @State probeText: string = '';
  @State saveInfo: string = '';
  @State busy: boolean = false;
  @State notice: string = '';
  @State engine: EngineInfo = { present: false, name: 'none', version: '', abi: 0 };
  @State selected: GameRecord | null = null;
  @State showDetail: boolean = false;

  aboutToAppear(): void {
    this.refresh();
  }

  refresh(): void {
    this.games = LibraryStore.get().list();
    this.engine = NativeBridge.info();
  }

  async importPack(): Promise<void> {
    if (this.busy) {
      return;
    }
    this.busy = true;
    this.notice = '正在选择安装包…';
    try {
      const viewPicker = new picker.DocumentViewPicker();
      const options = new picker.DocumentSelectOptions();
      options.maxSelectNumber = 1;
      options.fileSuffixFilters = ['.nxpack'];
      const uris = await viewPicker.select(options);
      if (uris.length === 0) {
        this.notice = '';
      } else {
        this.notice = '正在安装…';
        const ctx = getContext(this) as common.UIAbilityContext;
        const result: InstallResult = await PackInstaller.install(ctx, uris[0]);
        this.notice = result.message;
        if (result.ok) {
          this.refresh();
        }
      }
    } catch (e) {
      this.notice = '导入已取消';
    }
    this.busy = false;
  }

  launch(g: GameRecord): void {
    if (!this.engine.present) {
      this.notice = '未检测到兼容层引擎（libS2AEngine.so），请先按 docs/ENGINE.md 接入引擎';
      return;
    }
    router.pushUrl({ url: 'pages/Player', params: { titleId: g.titleId, engineId: g.engine } });
  }

  uninstall(g: GameRecord): void {
    const ctx = getContext(this) as common.UIAbilityContext;
    if (PackInstaller.uninstall(ctx, g.titleId)) {
      SaveStore.clear(ctx, g.titleId);   // snapshots die with the install
      this.showDetail = false;
      this.selected = null;
      this.notice = '已卸载 ' + g.name;
      this.refresh();
    } else {
      this.notice = '卸载失败';
    }
  }

  async importEngine(): Promise<void> {
    try {
      const picker_ = new picker.DocumentViewPicker();
      const opts = new picker.DocumentSelectOptions();
      opts.maxSelectNumber = 1;
      opts.fileSuffixFilters = ['.so'];
      const uris = await picker_.select(opts);
      if (uris.length === 0) {
        this.notice = '已取消';
        return;
      }
      const ctx = getContext(this) as common.UIAbilityContext;
      const dir = ctx.filesDir + '/engines';
      if (!fs.accessSync(dir)) {
        fs.mkdirSync(dir, true);
      }
      const uri = uris[0];
      let name = uri.substring(uri.lastIndexOf('/') + 1);
      if (name.length <= 3 || name.substring(name.length - 3) !== '.so') {
        name = 'engine_' + Date.now() + '.so';
      }
      const target = dir + '/' + name;
      if (fs.accessSync(target)) {
        fs.unlinkSync(target);
      }
      const src = fs.openSync(uri, fs.OpenMode.READ_ONLY);
      try {
        fs.copyFileSync(src.fd, target);
      } finally {
        fs.closeSync(src);
      }
      DeckLog.append(ctx, 'engine import ' + name);
      this.refresh();
      this.notice = '已导入 ' + name + '，点「引擎全部自检」验证';
    } catch (e) {
      this.notice = '导入失败：' + JSON.stringify(e);
    }
  }

  probeAll(): void {
    const list = this.engineList();
    if (list.length === 0) {
      this.logText = '(没有可装载的引擎)';
      return;
    }
    let out = '';
    for (const e of list) {
      const r = NativeBridge.probeEngine(e.id);
      if (r.ok) {
        const ms = r.ms !== undefined ? r.ms : 0;
        out += '✓ ' + e.id + '  ' + ms + ' ms\n';
      } else {
        const reason = r.reason !== undefined ? r.reason : 'unknown';
        const code = r.code !== undefined ? ' (' + r.code + ')' : '';
        out += '✗ ' + e.id + '  ' + reason + code + '\n';
        DeckLog.append(getContext(this) as common.UIAbilityContext, 'probe fail ' + e.id + ' ' + reason);
      }
    }
    this.logText = out;
  }

  saveAction(kind: string): void {
    if (this.selected === null) {
      return;
    }
    const ctx = getContext(this) as common.UIAbilityContext;
    const g = this.selected as GameRecord;
    let msg = '';
    if (kind === 'create') {
      msg = SaveStore.create(ctx, g.titleId);
    } else if (kind === 'restore') {
      msg = SaveStore.restoreLatest(ctx, g.titleId);
    } else {
      msg = SaveStore.clear(ctx, g.titleId);
    }
    DeckLog.append(ctx, 'saves ' + kind + ' ' + g.titleId + ' ' + msg);
    this.notice = msg;
    this.saveInfo = SaveStore.summary(ctx, g.titleId);
  }

  runProbe(): void {
    if (this.selected === null) {
      return;
    }
    const r = NativeBridge.probeEngine(this.selected.engine);
    if (r.ok) {
      const name = r.name !== undefined && r.name.length > 0 ? r.name : (r.engine !== undefined ? r.engine : '');
      const ms = r.ms !== undefined ? r.ms : 0;
      this.probeText = '自检通过 · ' + name + ' · ' + ms + ' ms';
    } else {
      const reason = r.reason !== undefined ? r.reason : 'unknown';
      const code = r.code !== undefined ? ' (' + r.code + ')' : '';
      this.probeText = '自检失败 · ' + reason + code;
    }
  }

  engineList(): EngineEntry[] {
    const list = this.engine.engines;
    if (list === undefined) {
      return [];
    }
    return list;
  }

  readLogFile(ctx: common.UIAbilityContext, name: string): string {
    try {
      const path = ctx.filesDir + '/logs/' + name;
      if (!fs.accessSync(path)) {
        return '(no ' + name + ')';
      }
      return fs.readTextSync(path);
    } catch (e) {
      return '(read failed)';
    }
  }

  async exportDiag(): Promise<void> {
    try {
      const ctx = getContext(this) as common.UIAbilityContext;
      const info = NativeBridge.info();
      const games = LibraryStore.get().list();
      const log = DeckLog.read(ctx);
      let text = 'NXDeck diagnostics\n';
      text += 'engine: ' + info.name + ' ' + info.version + ' (abi ' + info.abi + ')\n';
      text += 'host: ' + NativeBridge.hostVersion() + '\n';
      if (info.engines !== undefined) {
        for (const e of info.engines) {
          const src = e.source !== undefined ? e.source : 'builtin';
          const where = e.path !== undefined ? e.path : '';
          text += '  - ' + e.id + ' ' + e.name + ' ' + e.version + ' abi ' + e.abi +
            ' [' + src + '] ' + where + '\n';
        }
      }
      text += 'games: ' + games.length + '\n';
      for (const g of games) {
        text += '  ' + g.titleId + ' ' + g.name + ' ' + g.version + ' engine=' + g.engine + '\n';
      }
      text += '\n--- log ---\n' + log;
      text += '\n--- vk ---\n' + this.readLogFile(ctx, 'vk.log');
      text += '\n--- aot ---\n' + this.readLogFile(ctx, 'aot.log');
      text += '\n--- deck ---\n' + this.readLogFile(ctx, 'deck.log');
      const dp = new picker.DocumentViewPicker();
      const opts = new picker.DocumentSaveOptions();
      opts.newFileNames = ['nxdeck-diag.txt'];
      const uris = await dp.save(opts);
      if (uris.length === 0) {
        this.notice = '已取消导出';
        return;
      }
      const file = fs.openSync(uris[0], fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);
      try {
        fs.writeSync(file.fd, text);
      } finally {
        fs.closeSync(file);
      }
      this.notice = '诊断已导出';
    } catch (e) {
      this.notice = '导出失败：' + JSON.stringify(e);
    }
  }

  refreshLog(): void {
    const ctx = getContext(this) as common.UIAbilityContext;
    const text = DeckLog.read(ctx);
    this.logText = text.length > 0 ? text : '(暂无日志)';
  }

  @Builder
  Header() {
    Column() {
      Text('NXDeck')
        .fontSize(26).fontWeight(FontWeight.Bold).fontColor('#FFFFFF')
      Text('鸿蒙原生游戏库 · HarmonyOS 7.0.0+')
        .fontSize(12).fontColor('#8FA3B8')
    }
    .alignItems(HorizontalAlign.Start)
    .width('100%')
    .padding({ left: 20, right: 20, top: 18, bottom: 10 })
  }

  @Builder
  GameCard(g: GameRecord) {
    Column() {
      Stack() {
        if (g.iconPath.length > 0) {
          Image('file://' + g.iconPath).width(64).height(64).borderRadius(12)
        } else {
          Text(g.name.length > 0 ? g.name.substring(0, 1) : 'N')
            .fontSize(26).fontColor('#FFFFFF')
            .width(64).height(64).borderRadius(12)
            .textAlign(TextAlign.Center)
            .backgroundColor('#1F6FEB')
        }
      }
      .width('100%').alignContent(Alignment.Center)

      Text(g.name)
        .fontSize(14).fontColor('#FFFFFF').maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis })
        .margin({ top: 8 })
      Text(g.version + ' · ' + formatSize(g.sizeBytes))
        .fontSize(11).fontColor('#8FA3B8').margin({ top: 3 })
    }
    .width('100%')
    .padding(12)
    .borderRadius(16)
    .backgroundColor('#13223A')
    .onClick(() => {
      this.selected = g;
      this.probeText = '';
      this.saveInfo = SaveStore.summary(getContext(this) as common.UIAbilityContext, g.titleId);
      this.showDetail = true;
    })
  }

  @Builder
  EmptyLibrary() {
    Column() {
      Text('库内还没有游戏').fontSize(16).fontColor('#FFFFFF')
      Text('从电脑端导出的 .nxpack 安装包会被导入到这里')
        .fontSize(12).fontColor('#8FA3B8').margin({ top: 6 })
      Button('导入 .nxpack')
        .margin({ top: 18 })
        .onClick(() => { this.importPack(); })
    }
    .width('100%').margin({ top: 80 })
  }

  @Builder
  LibraryPage() {
    if (this.games.length === 0) {
      this.EmptyLibrary()
    } else {
      Scroll() {
        Grid() {
          ForEach(this.games, (g: GameRecord) => {
            GridItem() {
              this.GameCard(g)
            }
          }, (g: GameRecord) => g.titleId)
        }
        .columnsTemplate('1fr 1fr')
        .columnsGap(10).rowsGap(10)
        .padding(16)
      }
      .layoutWeight(1)
    }
  }

  @Builder
  ImportPage() {
    Scroll() {
      Column() {
        Text('安装一个游戏').fontSize(18).fontColor('#FFFFFF')
        Column() {
          Text('1. 在电脑上用移植工具把你的游戏导出为 .nxpack').fontSize(13).fontColor('#C6D2E4')
          Text('2. 安装包是 zip 结构：manifest.json + payload/ + 可选 icon.png').fontSize(13).fontColor('#C6D2E4')
          Text('3. 本应用只管理库与启动，不含兼容层引擎与任何游戏内容').fontSize(13).fontColor('#C6D2E4')
          Text('4. 安装包与数据只保存在本机').fontSize(13).fontColor('#C6D2E4')
        }
        .alignItems(HorizontalAlign.Start)
        .margin({ top: 12 })

        Button(this.busy ? '正在处理…' : '选择 .nxpack 安装包')
          .enabled(!this.busy)
          .margin({ top: 22 })
          .onClick(() => { this.importPack(); })

        if (this.notice.length > 0) {
          Text(this.notice).fontSize(12).fontColor('#F2C94C').margin({ top: 14 })
        }
      }
      .alignItems(HorizontalAlign.Start)
      .width('100%').padding(20)
    }
    .layoutWeight(1)
  }

  @Builder
  SettingsPage() {
    Scroll() {
      Column() {
        Column() {
          Text('兼容层引擎').fontSize(14).fontColor('#8FA3B8')
          Text(this.engine.present ? this.engine.name + ' ' + this.engine.version : '未接入')
            .fontSize(16).fontColor('#FFFFFF').margin({ top: 4 })
          Text('ABI ' + this.engine.abi + (this.engine.present ? '' : ' · 应用只做库管理，运行需要引擎'))
            .fontSize(11).fontColor('#8FA3B8').margin({ top: 3 })
          if (this.engineList().length > 0) {
            ForEach(this.engineList(), (e: EngineEntry) => {
              Text('· ' + e.id + '  ' + e.version + '  (' + e.name + ' · ' +
                (e.source !== undefined ? e.source : 'builtin') + ')')
                .fontSize(11).fontColor('#C6D2E4').margin({ top: 4 })
            }, (e: EngineEntry) => e.name)
          }
          Button('导入引擎库(.so)')
            .margin({ top: 10 })
            .onClick(() => { this.importEngine(); })
        }
        .alignItems(HorizontalAlign.Start)
        .width('100%').padding(16).borderRadius(16).backgroundColor('#13223A')

        Column() {
          Text('运行日志').fontSize(14).fontColor('#8FA3B8')
          Button(this.logText.length > 0 ? '刷新日志' : '读取日志')
            .margin({ top: 6 })
            .onClick(() => { this.refreshLog(); })
          Button('导出诊断')
            .margin({ top: 6 })
            .onClick(() => { this.exportDiag(); })
          Button('引擎全部自检')
            .margin({ top: 6 })
            .onClick(() => { this.probeAll(); })
          if (this.logText.length > 0) {
            Scroll() {
              Text(this.logText).fontSize(10).fontColor('#C6D2E4')
            }
            .width('100%').height(180).margin({ top: 6 })
            .align(Alignment.TopStart)
          }
        }
        .alignItems(HorizontalAlign.Start)
        .width('100%').padding(16).borderRadius(16).backgroundColor('#13223A').margin({ top: 12 })

        Column() {
          Text('游戏库占用').fontSize(14).fontColor('#8FA3B8')
          Text(formatSize(LibraryStore.get().totalBytes()) + ' · ' + this.games.length + ' 款')
            .fontSize(16).fontColor('#FFFFFF').margin({ top: 4 })
        }
        .alignItems(HorizontalAlign.Start)
        .width('100%').padding(16).borderRadius(16).backgroundColor('#13223A').margin({ top: 12 })

        Column() {
          Text('主机版本 ' + NativeBridge.hostVersion() + ' · NXDeck 0.1.0').fontSize(11).fontColor('#5B6573')
          Text('仅用于运行你自己拥有的游戏备份').fontSize(11).fontColor('#5B6573').margin({ top: 4 })
        }
        .alignItems(HorizontalAlign.Start)
        .width('100%').margin({ top: 18 })
      }
      .alignItems(HorizontalAlign.Start)
      .width('100%').padding(20)
    }
    .layoutWeight(1)
  }

  @Builder
  DetailOverlay() {
    Column() {
      Blank().backgroundColor(Color.Transparent).layoutWeight(1)
        .onClick(() => { this.showDetail = false; })
      Column() {
        if (this.selected !== null) {
          Text(this.selected.name).fontSize(20).fontColor('#FFFFFF')
          Text('版本 ' + this.selected.version + ' · ' + formatSize(this.selected.sizeBytes))
            .fontSize(12).fontColor('#8FA3B8').margin({ top: 6 })
          Text('引擎 ' + this.selected.engine)
            .fontSize(12).fontColor('#8FA3B8').margin({ top: 3 })
          if (this.probeText.length > 0) {
            Text(this.probeText)
              .fontSize(11)
              .fontColor(this.probeText.indexOf('通过') >= 0 ? '#4ADE80' : '#F87171')
              .margin({ top: 4 })
          }
          Text('存档 ' + this.saveInfo)
            .fontSize(11).fontColor('#8FA3B8').margin({ top: 8 })
          Row() {
            Button('创建快照')
              .backgroundColor('#2A3A55')
              .onClick(() => { this.saveAction('create'); })
            Button('恢复最近')
              .backgroundColor('#2A3A55')
              .margin({ left: 8 })
              .onClick(() => { this.saveAction('restore'); })
            Button('清理快照')
              .backgroundColor('#13223A')
              .margin({ left: 8 })
              .onClick(() => { this.saveAction('clear'); })
          }.margin({ top: 8 })
          Row() {
            Button('运行')
              .backgroundColor('#1F6FEB')
              .onClick(() => { this.showDetail = false; this.launch(this.selected as GameRecord); })
            Button('卸载')
              .backgroundColor('#2A3A55')
              .margin({ left: 12 })
              .onClick(() => { this.uninstall(this.selected as GameRecord); })
            Button('引擎自检')
              .backgroundColor('#2A3A55')
              .margin({ left: 12 })
              .onClick(() => { this.runProbe(); })
            Button('关闭')
              .backgroundColor('#13223A')
              .margin({ left: 12 })
              .onClick(() => { this.showDetail = false; })
          }.margin({ top: 20 })
        }
      }
      .width('100%').padding(22)
      .borderRadius({ topLeft: 20, topRight: 20 })
      .backgroundColor('#0F1C30')
    }
    .width('100%').height('100%')
    .backgroundColor('#66000000')
  }

  build() {
    Stack() {
      Column() {
        this.Header()
        Tabs({ index: this.curTab, barPosition: BarPosition.End }) {
          TabContent() { this.LibraryPage() }.tabBar('游戏库')
          TabContent() { this.ImportPage() }.tabBar('导入安装')
          TabContent() { this.SettingsPage() }.tabBar('设置')
        }
        .onChange((index: number) => { this.curTab = index; })
        .layoutWeight(1)
      }
      .width('100%').height('100%')
      .backgroundColor('#0B1220')

      if (this.showDetail) {
        this.DetailOverlay()
      }
    }
    .width('100%').height('100%')
  }
}
