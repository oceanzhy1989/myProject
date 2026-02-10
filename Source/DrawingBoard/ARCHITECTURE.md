# UE4 画图板 Undo/Redo 系统架构设计

## 1. 核心挑战

UE4 的 RenderTarget 绘制是**破坏性操作**（直接修改像素缓冲区），无法像文本编辑器那样简单地"反转操作"。因此需要专门的策略来支持撤销/重做。

## 2. 架构概览

```
┌─────────────────────────────────────────────────────┐
│                DrawingBoardController                │
│         (用户输入 → 笔画采集 → 命令生成)              │
│              Ctrl+Z / Ctrl+Y 快捷键                  │
└───────────────┬──────────────────┬──────────────────┘
                │ ExecuteCommand   │ Undo/Redo
                ▼                  ▼
┌─────────────────────────────────────────────────────┐
│                  DrawingHistory                      │
│            (Undo栈 / Redo栈 / 内存管理)              │
│                                                     │
│  ┌─────────────────┐    ┌─────────────────┐         │
│  │   Undo Stack    │    │   Redo Stack    │         │
│  │  [Cmd1][Cmd2].. │    │  [Cmd5][Cmd4]   │         │
│  └─────────────────┘    └─────────────────┘         │
│         内存预算管理 (256MB, 自动淘汰旧命令)           │
└───────────────┬─────────────────────────────────────┘
                │ Execute / Undo / Redo
                ▼
┌─────────────────────────────────────────────────────┐
│               DrawingCommand (抽象)                   │
│                                                     │
│  ┌──────────────┬──────────────┬──────────────┐     │
│  │StrokeDrawCmd │ClearCanvasCmd│  FillCommand  │     │
│  │  (笔画绘制)  │  (清除画布)   │  (区域填充)   │     │
│  └──────┬───────┴──────┬───────┴──────┬───────┘     │
│         │              │              │             │
│  ┌──────▼──────────────▼──────────────▼───────┐     │
│  │          FCanvasSnapshot                    │     │
│  │    (执行前的像素快照，用于Undo恢复)           │     │
│  │    支持区域快照和全画布快照                    │     │
│  └────────────────────────────────────────────┘     │
└───────────────┬─────────────────────────────────────┘
                │ 材质渲染 / 像素读写
                ▼
┌─────────────────────────────────────────────────────┐
│                  DrawingCanvas                       │
│           (RenderTarget + 材质管理)                   │
│                                                     │
│  ┌───────────────────────────────┐                  │
│  │   UTextureRenderTarget2D     │ ← 实际画布        │
│  │   (材质渲染笔刷印章到此RT)    │                   │
│  └───────────────────────────────┘                  │
│  ┌───────────────────────────────┐                  │
│  │   MaterialInstanceDynamic    │ ← 笔刷材质        │
│  │   (BrushColor/Opacity/       │                   │
│  │    Hardness/Mask 参数)       │                   │
│  └───────────────────────────────┘                  │
│  像素读写接口 (ReadPixels / WritePixels)             │
└─────────────────────────────────────────────────────┘
```

## 3. Undo/Redo 策略：快照 + 重放 混合方案

### 3.1 Execute（首次执行）
```
1. 计算笔画包围盒 (BoundingBox)
2. 在包围盒区域读取当前像素 → 保存为 FCanvasSnapshot
3. 通过材质渲染笔画到 RenderTarget
```

### 3.2 Undo（撤销）
```
1. 从 FCanvasSnapshot 恢复像素到 RenderTarget
   - 区域快照：只恢复包围盒区域（高效）
   - 全画布快照：恢复整个画布（用于Fill/Clear等全局操作）
```

### 3.3 Redo（重做）
```
1. 重新执行渲染操作（不需要重新保存快照，因为快照在首次Execute时已保存）
```

## 4. 内存管理策略

| 策略 | 说明 |
|------|------|
| **区域快照** | 笔画命令只保存包围盒区域的像素，而非全画布 |
| **内存预算** | 默认256MB上限，超出时自动从Undo栈底淘汰旧命令 |
| **步数上限** | 默认最多100步，可配置 |
| **智能阈值** | 当区域>50%画布时自动降级为全画布快照，避免区域读取的额外开销 |

### 内存估算示例（2048x2048 画布）
- 全画布快照: 2048 × 2048 × 4 bytes = **16 MB**
- 小笔画快照（5%区域）: ~**0.8 MB**
- 256MB预算 ≈ 16次全画布 或 320次小笔画

## 5. 数据流

### 完整的绘制→撤销→重做流程
```
用户按下鼠标
  → Controller.BeginStroke()
  → 创建 FBrushStroke, 记录初始点

用户移动鼠标 (每帧)
  → Controller.UpdateStroke()
  → 添加采样点到 FBrushStroke

用户释放鼠标
  → Controller.EndStroke()
  → 创建 UStrokeDrawCommand (封装 FBrushStroke)
  → History.ExecuteCommand(Cmd)
      → 清空 Redo 栈
      → Cmd.Execute(Canvas)
          → CaptureSnapshot() → 保存包围盒区域像素
          → RenderStroke()    → 通过材质渲染笔画
      → 压入 Undo 栈
      → 检查内存预算

用户按下 Ctrl+Z
  → History.Undo()
      → 从 Undo 栈弹出 Cmd
      → Cmd.Undo(Canvas)
          → RestoreSnapshot() → 恢复保存的像素
      → 压入 Redo 栈

用户按下 Ctrl+Y
  → History.Redo()
      → 从 Redo 栈弹出 Cmd
      → Cmd.Redo(Canvas)
          → RenderStroke()    → 重新渲染笔画
      → 压回 Undo 栈
```

## 6. 关键设计决策

### Q: 为什么用快照而不是纯命令重放？
**A:** 纯重放需要从空画布开始重放所有前序命令才能恢复到任意状态，O(n)时间复杂度。快照方案 Undo 是 O(1)，代价是内存。考虑到画图板的操作频率和用户体验要求（撤销必须即时），快照方案更合适。

### Q: 为什么不保存全画布快照？
**A:** 2048x2048 BGRA8 全画布 = 16MB。如果每一笔都保存全画布，100步就是1.6GB，不可接受。区域快照根据笔画包围盒只保存受影响区域，通常只有全画布的5-20%。

### Q: 为什么 Redo 是重新渲染而不是保存 Execute 后的快照？
**A:** 如果保存执行前和执行后两份快照，内存消耗翻倍。由于笔画数据已经完整记录，重新渲染的成本很低（远小于一帧），因此只保存执行前快照更划算。

## 7. 文件结构
```
Source/DrawingBoard/
├── Public/
│   ├── BrushStroke.h              # 笔画数据结构
│   ├── DrawingCommand.h           # 命令基类 + 具体命令
│   ├── DrawingHistory.h           # Undo/Redo 历史管理器
│   ├── DrawingCanvas.h            # 画布组件
│   └── DrawingBoardController.h   # 用户交互控制器
├── Private/
│   ├── DrawingCommand.cpp
│   ├── DrawingHistory.cpp
│   ├── DrawingCanvas.cpp
│   └── DrawingBoardController.cpp
└── ARCHITECTURE.md                # 本文档
```
