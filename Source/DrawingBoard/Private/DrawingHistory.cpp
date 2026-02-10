// DrawingHistory.cpp
// Undo/Redo 历史管理器实现

#include "DrawingHistory.h"
#include "DrawingCanvas.h"

UDrawingHistory::UDrawingHistory()
{
    MaxHistorySteps = 100;
    MemoryBudget = 256 * 1024 * 1024; // 256MB
}

void UDrawingHistory::Initialize(UDrawingCanvas* InCanvas)
{
    Canvas = InCanvas;
    ClearHistory();
}

// ============================================================================
// 命令执行
// ============================================================================

void UDrawingHistory::ExecuteCommand(UDrawingCommand* Command)
{
    if (!Command || !Canvas)
    {
        UE_LOG(LogTemp, Warning, TEXT("DrawingHistory::ExecuteCommand - Invalid command or canvas"));
        return;
    }

    // 执行新命令时，清空Redo栈（标准undo/redo行为：
    // 在历史中间插入新操作会丢弃后续的redo记录）
    ClearRedoStack();

    // 执行命令（命令内部会保存undo快照）
    Command->Execute(Canvas);

    // 压入Undo栈
    UndoStack.Add(Command);
    CurrentMemoryUsage += Command->GetMemoryUsage();

    // 检查步数限制
    if (MaxHistorySteps > 0 && UndoStack.Num() > MaxHistorySteps)
    {
        // 移除最旧的命令
        UDrawingCommand* OldestCmd = UndoStack[0];
        CurrentMemoryUsage -= OldestCmd->GetMemoryUsage();
        UndoStack.RemoveAt(0);
        // OldestCmd由UObject GC管理，不需要手动delete
    }

    // 强制执行内存预算
    EnforceMemoryBudget();

    // 广播事件
    BroadcastHistoryChanged();
    OnCommandExecuted.Broadcast(Command->GetDescription());

    UE_LOG(LogTemp, Log, TEXT("执行命令: %s (Undo栈: %d, 内存: %.2f MB)"),
        *Command->GetDescription(),
        UndoStack.Num(),
        CurrentMemoryUsage / (1024.0 * 1024.0));
}

// ============================================================================
// Undo/Redo 操作
// ============================================================================

bool UDrawingHistory::Undo()
{
    if (!CanUndo() || !Canvas)
    {
        return false;
    }

    // 从Undo栈顶弹出
    UDrawingCommand* Command = UndoStack.Pop();

    // 执行撤销
    Command->Undo(Canvas);

    // 压入Redo栈
    RedoStack.Add(Command);

    BroadcastHistoryChanged();

    UE_LOG(LogTemp, Log, TEXT("撤销: %s (Undo栈: %d, Redo栈: %d)"),
        *Command->GetDescription(), UndoStack.Num(), RedoStack.Num());

    return true;
}

bool UDrawingHistory::Redo()
{
    if (!CanRedo() || !Canvas)
    {
        return false;
    }

    // 从Redo栈顶弹出
    UDrawingCommand* Command = RedoStack.Pop();

    // 执行重做
    Command->Redo(Canvas);

    // 压回Undo栈
    UndoStack.Add(Command);

    BroadcastHistoryChanged();

    UE_LOG(LogTemp, Log, TEXT("重做: %s (Undo栈: %d, Redo栈: %d)"),
        *Command->GetDescription(), UndoStack.Num(), RedoStack.Num());

    return true;
}

int32 UDrawingHistory::UndoMultiple(int32 Steps)
{
    int32 ActualSteps = 0;
    Steps = FMath::Max(0, Steps);

    for (int32 i = 0; i < Steps && CanUndo(); ++i)
    {
        if (Undo())
        {
            ++ActualSteps;
        }
        else
        {
            break;
        }
    }
    return ActualSteps;
}

int32 UDrawingHistory::RedoMultiple(int32 Steps)
{
    int32 ActualSteps = 0;
    Steps = FMath::Max(0, Steps);

    for (int32 i = 0; i < Steps && CanRedo(); ++i)
    {
        if (Redo())
        {
            ++ActualSteps;
        }
        else
        {
            break;
        }
    }
    return ActualSteps;
}

void UDrawingHistory::UndoToIndex(int32 TargetIndex)
{
    TargetIndex = FMath::Clamp(TargetIndex, 0, UndoStack.Num());
    int32 StepsToUndo = UndoStack.Num() - TargetIndex;

    if (StepsToUndo > 0)
    {
        UndoMultiple(StepsToUndo);
    }
    else if (StepsToUndo < 0)
    {
        // TargetIndex大于当前位置，需要Redo
        RedoMultiple(-StepsToUndo);
    }
}

// ============================================================================
// 状态查询
// ============================================================================

FString UDrawingHistory::GetUndoDescription() const
{
    if (UndoStack.Num() > 0)
    {
        return FString::Printf(TEXT("撤销 %s"), *UndoStack.Last()->GetDescription());
    }
    return TEXT("");
}

FString UDrawingHistory::GetRedoDescription() const
{
    if (RedoStack.Num() > 0)
    {
        return FString::Printf(TEXT("重做 %s"), *RedoStack.Last()->GetDescription());
    }
    return TEXT("");
}

TArray<FString> UDrawingHistory::GetHistoryDescriptions() const
{
    TArray<FString> Descriptions;

    // 按时间顺序列出所有Undo栈中的命令
    for (int32 i = 0; i < UndoStack.Num(); ++i)
    {
        Descriptions.Add(FString::Printf(TEXT("[%d] %s"), i + 1, *UndoStack[i]->GetDescription()));
    }

    // 标记当前位置
    Descriptions.Add(TEXT("--- 当前位置 ---"));

    // 按时间逆序列出Redo栈（最近撤销的在前）
    for (int32 i = RedoStack.Num() - 1; i >= 0; --i)
    {
        Descriptions.Add(FString::Printf(TEXT("[已撤销] %s"), *RedoStack[i]->GetDescription()));
    }

    return Descriptions;
}

// ============================================================================
// 清理
// ============================================================================

void UDrawingHistory::ClearHistory()
{
    UndoStack.Empty();
    RedoStack.Empty();
    CurrentMemoryUsage = 0;
    BroadcastHistoryChanged();

    UE_LOG(LogTemp, Log, TEXT("历史记录已清除"));
}

void UDrawingHistory::ClearRedoStack()
{
    for (UDrawingCommand* Cmd : RedoStack)
    {
        if (Cmd)
        {
            CurrentMemoryUsage -= Cmd->GetMemoryUsage();
        }
    }
    RedoStack.Empty();
}

// ============================================================================
// 内部方法
// ============================================================================

void UDrawingHistory::EnforceMemoryBudget()
{
    // 从Undo栈底部移除旧命令直到内存回到预算内
    while (CurrentMemoryUsage > MemoryBudget && UndoStack.Num() > 1)
    {
        UDrawingCommand* OldestCmd = UndoStack[0];
        int64 FreedMemory = OldestCmd->GetMemoryUsage();
        CurrentMemoryUsage -= FreedMemory;
        UndoStack.RemoveAt(0);

        UE_LOG(LogTemp, Log, TEXT("内存淘汰: %s (释放 %.2f MB, 剩余 %.2f MB)"),
            *OldestCmd->GetDescription(),
            FreedMemory / (1024.0 * 1024.0),
            CurrentMemoryUsage / (1024.0 * 1024.0));
    }
}

void UDrawingHistory::RecalculateMemoryUsage()
{
    CurrentMemoryUsage = 0;
    for (const UDrawingCommand* Cmd : UndoStack)
    {
        if (Cmd) CurrentMemoryUsage += Cmd->GetMemoryUsage();
    }
    for (const UDrawingCommand* Cmd : RedoStack)
    {
        if (Cmd) CurrentMemoryUsage += Cmd->GetMemoryUsage();
    }
}

void UDrawingHistory::BroadcastHistoryChanged()
{
    OnHistoryChanged.Broadcast();
}
