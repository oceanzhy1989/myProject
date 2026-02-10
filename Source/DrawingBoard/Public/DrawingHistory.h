// DrawingHistory.h
// Undo/Redo 历史管理器
//
// 核心职责：
//   1. 维护Undo栈和Redo栈
//   2. 内存预算管理（自动淘汰最旧的命令）
//   3. 提供撤销/重做操作接口
//   4. 广播状态变更事件（供UI更新）

#pragma once

#include "CoreMinimal.h"
#include "DrawingCommand.h"
#include "DrawingHistory.generated.h"

class UDrawingCanvas;

/** Undo/Redo状态变更委托 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnHistoryChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCommandExecuted, const FString&, Description);

/**
 * 绘图历史管理器
 * 管理命令的执行、撤销和重做
 *
 * 内存管理策略：
 *   - 设定总内存预算（默认256MB）
 *   - 当内存超出预算时，从Undo栈底部移除最旧的命令
 *   - 执行新命令时清空Redo栈（标准行为）
 *   - 支持设置最大历史步数上限
 */
UCLASS(BlueprintType)
class UDrawingHistory : public UObject
{
    GENERATED_BODY()

public:
    UDrawingHistory();

    // ========================================================================
    // 初始化
    // ========================================================================

    /** 初始化历史管理器，绑定到指定画布 */
    UFUNCTION(BlueprintCallable, Category = "Drawing|History")
    void Initialize(UDrawingCanvas* InCanvas);

    // ========================================================================
    // 命令执行
    // ========================================================================

    /**
     * 执行一个新命令并压入Undo栈
     * 会自动清空Redo栈
     */
    UFUNCTION(BlueprintCallable, Category = "Drawing|History")
    void ExecuteCommand(UDrawingCommand* Command);

    // ========================================================================
    // Undo/Redo 操作
    // ========================================================================

    /** 撤销最近的一个命令 */
    UFUNCTION(BlueprintCallable, Category = "Drawing|History")
    bool Undo();

    /** 重做最近撤销的一个命令 */
    UFUNCTION(BlueprintCallable, Category = "Drawing|History")
    bool Redo();

    /** 连续撤销多步 */
    UFUNCTION(BlueprintCallable, Category = "Drawing|History")
    int32 UndoMultiple(int32 Steps);

    /** 连续重做多步 */
    UFUNCTION(BlueprintCallable, Category = "Drawing|History")
    int32 RedoMultiple(int32 Steps);

    /** 撤销到指定的历史位置 (0 = 初始状态) */
    UFUNCTION(BlueprintCallable, Category = "Drawing|History")
    void UndoToIndex(int32 TargetIndex);

    // ========================================================================
    // 状态查询
    // ========================================================================

    /** 是否可以撤销 */
    UFUNCTION(BlueprintPure, Category = "Drawing|History")
    bool CanUndo() const { return UndoStack.Num() > 0; }

    /** 是否可以重做 */
    UFUNCTION(BlueprintPure, Category = "Drawing|History")
    bool CanRedo() const { return RedoStack.Num() > 0; }

    /** 获取Undo栈中的命令数量 */
    UFUNCTION(BlueprintPure, Category = "Drawing|History")
    int32 GetUndoCount() const { return UndoStack.Num(); }

    /** 获取Redo栈中的命令数量 */
    UFUNCTION(BlueprintPure, Category = "Drawing|History")
    int32 GetRedoCount() const { return RedoStack.Num(); }

    /** 获取当前历史位置索引 */
    UFUNCTION(BlueprintPure, Category = "Drawing|History")
    int32 GetCurrentIndex() const { return UndoStack.Num(); }

    /** 获取下一个undo操作的描述 */
    UFUNCTION(BlueprintPure, Category = "Drawing|History")
    FString GetUndoDescription() const;

    /** 获取下一个redo操作的描述 */
    UFUNCTION(BlueprintPure, Category = "Drawing|History")
    FString GetRedoDescription() const;

    /** 获取完整的历史描述列表（用于历史面板UI） */
    UFUNCTION(BlueprintCallable, Category = "Drawing|History")
    TArray<FString> GetHistoryDescriptions() const;

    /** 获取当前总内存占用（字节） */
    UFUNCTION(BlueprintPure, Category = "Drawing|History")
    int64 GetTotalMemoryUsage() const { return CurrentMemoryUsage; }

    // ========================================================================
    // 配置
    // ========================================================================

    /** 最大历史步数 (0 = 无限制) */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drawing|History", meta = (ClampMin = "0"))
    int32 MaxHistorySteps = 100;

    /** 内存预算上限（字节），超出后自动淘汰旧命令 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drawing|History")
    int64 MemoryBudget = 256 * 1024 * 1024; // 256MB

    // ========================================================================
    // 事件
    // ========================================================================

    /** 历史状态变更时广播（Undo/Redo可用性改变） */
    UPROPERTY(BlueprintAssignable, Category = "Drawing|History")
    FOnHistoryChanged OnHistoryChanged;

    /** 命令执行完毕时广播 */
    UPROPERTY(BlueprintAssignable, Category = "Drawing|History")
    FOnCommandExecuted OnCommandExecuted;

    // ========================================================================
    // 清理
    // ========================================================================

    /** 清除所有历史记录 */
    UFUNCTION(BlueprintCallable, Category = "Drawing|History")
    void ClearHistory();

private:
    /** 关联的画布 */
    UPROPERTY()
    UDrawingCanvas* Canvas = nullptr;

    /** Undo栈（栈顶 = 数组末尾 = 最近执行的命令） */
    UPROPERTY()
    TArray<UDrawingCommand*> UndoStack;

    /** Redo栈（栈顶 = 数组末尾 = 最近撤销的命令） */
    UPROPERTY()
    TArray<UDrawingCommand*> RedoStack;

    /** 当前所有命令的总内存占用 */
    int64 CurrentMemoryUsage = 0;

    /** 强制执行内存预算，从Undo栈底部淘汰旧命令 */
    void EnforceMemoryBudget();

    /** 清空Redo栈并释放内存 */
    void ClearRedoStack();

    /** 重新计算内存占用 */
    void RecalculateMemoryUsage();

    /** 广播状态变更 */
    void BroadcastHistoryChanged();
};
