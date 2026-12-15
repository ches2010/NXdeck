# AOT 载体（nx_aot）

按 `S2Arm-鸿蒙技术报告` 与 `NX2Harmony-技术报告` 的共同路线，兼容层引擎的骨架是：

1. **同 ISA 二进制**：目标码本来就是 aarch64，不需要 ARM→ARM 翻译器；
2. **16 KB 分段载体**：按段映射、按段授权，**不出现可写可执行页**；
3. **RELA 重定位**：把模块内的外部符号指向宿主提供的实现（HLE）；
4. **musl TLS 布局**：`tpidr_el0 - 272` 这一偏移必须实测确认，不能照抄。

`entry/src/main/cpp/nx_aot/` 就是这四件事的载体实现，`aottest` 引擎负责在真机上把它跑一遍。

## 边界（很重要）

- 载体**只装载、不翻译**：它不做任何 ARM→ARM 指令改写，也不含任何游戏代码；
- 自测模块 `guest/guest_module.c` 是本仓库自己写的 6 行函数（`guest_answer`/`guest_sum`/`guest_name`），
  用来验证加载、重定位、调用这条链；
- 测试模块在构建期被**内嵌**进 `libnxnaotengine.so`（`tools/embed_binary.cmake` 把 `libnxguesttest.so`
  转成 C 字节数组），因为 HAP 内的原生库并不是文件系统里的真实文件，运行时 `fopen` 拿不到；
- 真实引擎接进来时，把上游产出的 `.so` 放到同名路径即可，载体代码不需要改。

## 实现要点

| 步骤 | 做法 | 约束 |
|---|---|---|
| 保留地址空间 | 汇总 `PT_LOAD` 的 `[p_vaddr, p_vaddr+p_memsz)`，按 16 KB 向上取整，`mmap(PROT_NONE)` 一次保留 | 避免段间被别的分配插空 |
| 段落地 | 每段 `MAP_FIXED` 映射为 `RW`，拷贝 `p_filesz`，`p_memsz` 余下清零 | 先写后授权，避免执行可写页 |
| 授权 | 按 `PF_R/W/X` 逐段 `mprotect`，`W|X` 同时出现即标记 `rwx_seen` 并判失败 | 无 RWX |
| 动态信息 | 解析 `PT_DYNAMIC`：`DT_SYMTAB/STRTAB/RELA/JMPREL/NEEDED` | `DT_NEEDED` 只记录不递归加载 |
| 重定位 | `R_AARCH64_RELATIVE`、`GLOB_DAT`、`JUMP_SLOT`、`ABS64`；其余计入 `skipped` | 未解析符号计入 `unresolved`，置 0 但记录 |
| 符号解析 | 先查模块自身 `.dynsym`，再 `dlsym(RTLD_DEFAULT)` | 真实引擎在此换成 HLE 表 |
| TLS | 读 `tpidr_el0`，与一个 `__thread int` 的地址相减得偏移 | 实测值写进 `aot.log`，不硬编码 |

## 自测流程（真机）

1. 装好 HAP，进入 设置 → 引擎全部自检；
2. 期望 `aot.log` 出现：

```
init abi=1
tls tpidr_el0=0x... var=0x... delta=-272 (musl reference -272)
carrier loaded path=/data/storage/.../libnxguesttest.so segments=4 span=... relocs(rel=... glob=0 jmp=0 abs=0 skipped=0) rwx=0
guest call guest_answer()=42 guest_sum(10)=55
```

3. 引擎清单里会多出 `aottest`（`libnxnaotengine.so`，`aottest 0.1.0`）。

判断标准：

- `delta` 为负且接近 -272（不同 libc/版本可能略有差异，必须记录实测值）；
- `rwx=0` 且不报 "carrier produced a writable+executable page"；
- `guest_answer()=42`、`guest_sum(10)=55` 说明重定位与跨段调用都对。

## 排障记录（v0.9.0 真机）

首次真机自检报 `probe fail aottest init_failed`，且没有生成 `aot.log`。两个原因：

1. **根目录没配置**：`Index` 页从未调用 `setRoots`，只有运行页才调用，导致引擎拿到的 `files_root` 是空串，
   日志路径退化成 `/logs/aot.log`，`fopen` 失败且静默。
   修复：`EntryAbility.onCreate` 里统一 `NativeBridge.setRoots(filesDir, cacheDir)`。
2. **HAP 内的 `.so` 不是文件**：`dladdr()` 得到的是包内路径，`fopen` 打不开。
   修复：测试模块改为构建期内嵌，走 `Module::LoadImage()`；`Module::Load(path)` 仍保留给真实引擎产物（落在
   `files/games/<titleId>/` 这类真实路径）。

### v0.9.1 → v0.9.2：载体三个真 bug

根目录修好后 `aot.log` 终于有内容，暴露出载体自身的问题：

1. **段共享页被覆盖**：测试模块只有 4.7 KB，4 个 `PT_LOAD` 落在同一个 16 KB 页内；
   旧实现逐段 `MAP_FIXED`，后一段把前一段的字节清零，`.dynsym` 被抹掉 → `guest symbols not found`。
   现在改为**一次保留整个 span、写完后按页授权**，不再逐段重映射。
2. **粒度选错**：之前固定 16 KB 对齐会强并段；改为 `sysconf(_SC_PAGESIZE)`（本机 4 KB），
   16 KB 页的系统上同一份代码自然按 16 KB 走。
3. **状态不重置**：`segments` 跨次累加到 4/8/12，`reserved` 每次泄漏；现在 `LoadImage()` 入口
   `Unload()` 并清零统计，失败路径也释放。

另外，`delta` 之前报出 `2723493288` 这种数值并不可用：**dlopen 出来的模块用的是动态 TLS 块**，
和 `tpidr_el0` 天然相距数 GB；报告里的 `-272` 是**静态 TLS**，只有链接进主可执行文件的代码才量得到。
现在日志会标 `kind=static` / `kind=dynamic(...)`，不再把假值当结论。

## 真机通过记录（v0.9.2）

```
carrier loaded origin=embedded segments=4 span=16384 syms=10 \
               relocs(rel=4 glob=4 jmp=4 abs=0 skipped=0 unresolved=6) rwx=0
carrier soname=libnxguesttest.so needed=1
guest call guest_answer()=42 guest_sum(10)=55
tls tpidr_el0=0x... delta=2722129640 kind=dynamic(dlopen module; static offset needs main-exe code)
```

读法：

| 字段 | 含义 | 通过条件 |
|---|---|---|
| `segments` | 实际落地的 `PT_LOAD` 段数 | 与模块一致，多次自检**保持不变**（不累加） |
| `syms` | `.dynsym` 条目数 | > 0；为 0 说明段内容被覆盖或符号计数失败 |
| `relocs(rel/glob/jmp/abs)` | 已处理的重定位数 | rel 与模块的数据指针数量相符 |
| `rwx` | 是否出现可写可执行页 | 必须 0 |
| `unresolved` | 外部符号未解析数 | 越接近 0 越好；非 0 时日志会列出前 8 个名字 |

`unresolved=6` 的来源：OHOS 对 dlopen 出来的对象**不把 libc 放进全局符号作用域**，
`dlsym(RTLD_DEFAULT, "memcpy")` 取不到。v0.9.3 起 `DefaultResolve()` 在 RTLD_DEFAULT 失败后
再查一次 `dlopen("libc.so")` 的句柄，并把仍未解析的名字写进日志，方便规划 HLE 表。

## HLE 基础表（v0.10.0）

`unresolved` 剩余的三类符号来自编译器运行时，不在 OHOS libc 里：

```
carrier unresolved: __register_frame_info,__at_fini,__deregister_frame_info
```

`nx_aot/hle_table.cpp` 用一个**显式小表**把它们映射成 no-op（含 `*_bases`、`__cxa_finalize`），
解析顺序为 `RTLD_DEFAULT → HLE 表 → libc 句柄`。这样 guest 调用不会跳到地址 0，
同时表里每一项都可审计——真实引擎接进来时，`nvn*`、`nn::os`、libc shim 都加在这张表里。

## 已知限制

1. **只覆盖 RELA 子集**（RELATIVE / GLOB_DAT / JUMP_SLOT / ABS64）；TLS 相关重定位（`TLS_TPREL64`、`TLSDESC`）尚未处理；
2. **不跑构造器**（`.init_array`），真实引擎若依赖需要补；
3. **不递归加载 `DT_NEEDED`**：依赖库需宿主先装载或用 HLE 直接提供符号；
4. **无内存保护之外的隔离**：模块与宿主同进程，真实引擎的沙箱策略需另行设计；
5. `unresolved` 剩余项多为 libc/工具链符号，`v0.9.3` 起先查 libc 句柄；真实引擎需要的 HLE 表（`nvn*`、`nn::os`）仍需按上游 ABI 逐项补。
